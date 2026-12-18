// SPDX-License-Identifier: MIT
#include "plugin/VoiceModel.hpp"
#include "engine/SettingsFile.hpp"
#include "core/vr/SettingsFile.hpp"

#include "core/Ini.hpp"
#include "core/Log.hpp"
#include "core/vr/TestRequest.hpp"
#include "plugin/Renderer.hpp"

#if !defined(MEVR_HAVE_LLAMA)
// Built without llama.cpp's header (external/llama-cpp absent: CI, a fresh clone): the model tier is off.
namespace mevr::host::voice_model {
void Init() {
    log::Info("voice model: off: this build has no llama.cpp runtime (tools/fetch-voice.ps1 -Llm, then configure again)");
}
void Shutdown() {}
void SignalStop() {}
std::uint32_t Ask(char const*, char const*, char const*) { return 0; }
bool TakeAnswer(std::uint32_t*, char*, std::uint32_t, std::uint32_t*) { return false; }
std::string StatusJson() { return "{\"loaded\": false, \"whyOff\": \"built without llama.cpp\"}"; }
}  // namespace mevr::host::voice_model
#else

#include "core/voice/Llm.hpp"
#include "core/voice/Assets.hpp"

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <format>
#include <mutex>
#include <string>
#include <thread>

namespace mevr::host::voice_model {

namespace fs = std::filesystem;
namespace json = vr::test_request;

namespace {

struct Request {
    std::uint32_t id = 0;
    std::string prefix, rest, gbnf;
};
struct Reply {
    std::uint32_t id = 0;
    std::string text;
    std::uint32_t ms = 0;
};

voice::llm::Runner gRunner;
std::thread gWorker;
std::mutex gMutex;
std::condition_variable gWake;
std::atomic<bool> gStop{false};
Request gPending;  // id 0: none
Reply gReply;      // id 0: none
std::atomic<std::uint32_t> gNextId{1};
std::atomic<bool> gLoaded{false};
std::string gWhyOff;
std::string gModelPath;
unsigned gAsked = 0, gAnswered = 0, gReplaced = 0;
std::uint32_t gLastPrefillMs = 0, gLastDecodeMs = 0;
std::string gLastAnswer;

std::wstring gSettingsPath;

double ReadNumber(wchar_t const* key, double fallback) {
    wchar_t text[64]{};
    mevr::vr::settings_file::String(L"Voice", key, L"", text, static_cast<DWORD>(std::size(text)), gSettingsPath.c_str());
    return ini::Number(ini::Utf8(fs::path(text))).value_or(fallback);
}

std::wstring ReadPath(wchar_t const* key) {
    wchar_t text[1024]{};
    mevr::vr::settings_file::String(L"Voice", key, L"", text, static_cast<DWORD>(std::size(text)), gSettingsPath.c_str());
    return text;
}

bool gChat = true;

fs::path DefaultOrderModel(fs::path const& dir) {
    auto const model = dir / L"model.gguf";
    std::error_code ec;
    if (!fs::is_regular_file(model, ec)) {
        for (auto const& entry : fs::directory_iterator(dir, ec)) {
            if (entry.path().extension() == L".gguf" && entry.is_regular_file(ec)) return entry.path();
        }
    }
    return model;
}

void WorkerMain(fs::path libraryDir, fs::path model, int threads) {
    voice::llm::Settings settings;
    settings.threads = threads;
    settings.chatTemplate = gChat;
    std::string error;
    bool loaded = false;
    try {  // a thread's escaping exception is std::terminate: the game gone
        loaded = gRunner.Load(libraryDir, model, settings, &error);
    } catch (std::exception const& e) {
        error = std::string("loading threw: ") + e.what();
    }
    if (!loaded) {
        std::lock_guard<std::mutex> lock(gMutex);
        gWhyOff = error;
        log::Warn("voice model: off: {}", error);
        return;
    }
    gLoaded.store(true);
    log::Info("voice model: {} loaded from {} in {} ms on {} threads", gRunner.Description(), ini::Utf8(model), gRunner.LoadMs(), threads);
    while (true) {
        Request request;
        {
            std::unique_lock<std::mutex> lock(gMutex);
            gWake.wait(lock, [] { return gStop.load(std::memory_order_acquire) || gPending.id != 0; });
            if (gStop.load(std::memory_order_acquire)) break;
            request = gPending;
            gPending = {};
        }
        std::string why;
        if (!gRunner.SetPrefix(request.prefix, &why)) {
            log::Warn("voice model: the prefix didn't decode: {}", why);
            continue;
        }
        voice::llm::Answer const answer = gRunner.Ask(request.rest, request.gbnf);
        std::lock_guard<std::mutex> lock(gMutex);
        gLastPrefillMs = answer.prefillMs;
        gLastDecodeMs = answer.decodeMs;
        gLastAnswer = answer.ok ? answer.text : "error: " + answer.error;
        gReply = {request.id, answer.ok ? answer.text : std::string(), answer.prefillMs + answer.decodeMs};
        ++gAnswered;
        log::Info("voice model: #{} -> \"{}\" ({} prompt tokens in {} ms, {} answer tokens in {} ms){}", request.id, gLastAnswer, answer.promptTokens, answer.prefillMs,
            answer.answerTokens, answer.decodeMs, answer.ok ? "" : " (an error: nothing given)");
    }
}

}  // namespace

void Init() {
    gSettingsPath = mevr::host::SettingsPath();
    if (gSettingsPath.empty()) return;
    if (ReadNumber(L"llm", 1.0) == 0.0) {
        gWhyOff = "[Voice] llm = 0";
        return;
    }
    // [Voice] llmChat = 0: the raw prompt, for a model not fine-tuned in the chat template (core/voice/Llm's Settings).
    gChat = ReadNumber(L"llmChat", 1.0) != 0.0;
    fs::path const asi = mevr::engine::AsiDir();
    std::wstring const dirSetting = ReadPath(L"llmDir");
    std::wstring const modelSetting = ReadPath(L"llmModel");
    fs::path dir = dirSetting.empty() ? asi / L"voice" / L"llm" : fs::path(dirSetting);
    std::error_code ec;
    if (dirSetting.empty()) {
        auto const shared = mevr::voice::assets::SharedDir();
        auto const legacy = mevr::voice::assets::LegacyDirs(asi);
        for (auto const& voiceDir : {shared, legacy[0], legacy[1], legacy[2]}) {
            if (voiceDir.empty()) continue;
            auto const candidate = voiceDir / L"llm";
            if (fs::is_regular_file(candidate / L"llama.dll", ec) &&
                (!modelSetting.empty() || fs::is_regular_file(DefaultOrderModel(candidate), ec))) {
                dir = candidate;
                break;
            }
        }
    }
    fs::path const model = modelSetting.empty() ? DefaultOrderModel(dir) : fs::path(modelSetting);
    if (!fs::exists(dir / L"llama.dll", ec)) {
        gWhyOff = std::format("no llama.dll in {} (tools/fetch-voice.ps1 -Llm, then tools/deploy-asi.ps1)", ini::Utf8(dir));
        log::Info("voice model: off: {}", gWhyOff);
        return;
    }
    if (!fs::exists(model, ec)) {
        gWhyOff = std::format("no model at {} (download it in MEVR Setup, or set [Voice] llmModel)", ini::Utf8(model));
        log::Info("voice model: off: {}", gWhyOff);
        return;
    }
    gModelPath = ini::Utf8(model);
    int const threads = static_cast<int>(ReadNumber(L"llmThreads", 4.0));
    gWorker = std::thread(WorkerMain, dir, model, std::clamp(threads, 1, 16));
}

void SignalStop() {
    gLoaded.store(false, std::memory_order_release);
    gStop.store(true, std::memory_order_release);
    gWake.notify_all();
    // Detach without blocking under loader lock so static ~std::thread() cannot call std::terminate() at process exit.
    if (gWorker.joinable()) gWorker.detach();
}

void Shutdown() {
    {
        std::lock_guard<std::mutex> lock(gMutex);
        gStop.store(true, std::memory_order_release);
    }
    gWake.notify_all();
    if (gWorker.joinable()) gWorker.join();
    gRunner.Unload();
    gLoaded.store(false);
}

std::uint32_t Ask(char const* prefix, char const* rest, char const* gbnf) {
    if (!gLoaded.load() || rest == nullptr) return 0;
    std::uint32_t const id = gNextId.fetch_add(1);
    {
        std::lock_guard<std::mutex> lock(gMutex);
        if (gPending.id != 0) ++gReplaced;
        gPending = {id, prefix != nullptr ? prefix : "", rest, gbnf != nullptr ? gbnf : ""};
        ++gAsked;
    }
    gWake.notify_one();
    return id;
}

bool TakeAnswer(std::uint32_t* id, char* text, std::uint32_t capacity, std::uint32_t* ms) {
    std::lock_guard<std::mutex> lock(gMutex);
    if (gReply.id == 0 || text == nullptr || capacity == 0) return false;
    if (id != nullptr) *id = gReply.id;
    if (ms != nullptr) *ms = gReply.ms;
    std::size_t const n = std::min<std::size_t>(gReply.text.size(), capacity - 1);
    std::memcpy(text, gReply.text.data(), n);
    text[n] = '\0';
    gReply = {};
    return true;
}

std::string StatusJson() {
    std::lock_guard<std::mutex> lock(gMutex);
    return std::format("{{\"loaded\": {}, \"model\": {}, \"whyOff\": {}, \"asked\": {}, \"answered\": {}, \"replaced\": {}, \"lastPrefillMs\": {}, \"lastDecodeMs\": {}, \"lastAnswer\": {}}}",
        gLoaded.load() ? "true" : "false", json::JsonString(gModelPath), json::JsonString(gWhyOff), gAsked, gAnswered, gReplaced, gLastPrefillMs, gLastDecodeMs,
        json::JsonString(gLastAnswer));
}

}  // namespace mevr::host::voice_model

#endif  // MEVR_HAVE_LLAMA
