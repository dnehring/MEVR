// SPDX-License-Identifier: MIT
#include "install/Voice.hpp"

#include "core/Ini.hpp"
#include "core/Json.hpp"
#include "core/voice/Assets.hpp"
#include "install/Detect.hpp"
#include "install/Downloads.hpp"
#include "install/Packs.hpp"
#include "install/Updates.hpp"

#include <Windows.h>

#include <algorithm>
#include <cctype>
#include <format>
#include <system_error>

namespace mevr::install::voice {
namespace {

namespace fs = std::filesystem;

constexpr char kMoonshineUrl[] = "https://github.com/moonshine-ai/moonshine/releases/download/v0.1.5/moonshine-voice-windows-x86_64.tar.gz";
constexpr char kModelsUrl[] = "https://huggingface.co/moonshine-ai/moonshine-voice-assets/resolve/main/model/";
constexpr char kModelsMirror[] = "https://download.moonshine.ai/model/";
constexpr char kLlamaUrl[] = "https://github.com/ggml-org/llama.cpp/releases/download/b12128/llama-b12128-bin-win-cpu-x64.zip";

struct Pinned {
    char const* name;
    std::uint64_t size;
    char const* sha256;
};

// tools/fetch-voice.ps1's eight files per streaming model, as Hugging Face served them on 2026-11-05.
constexpr Pinned kTiny[] = {
    {"streaming_config.json", 509ull, "74fe5ddebd63b17caf59e8a3b18c17547ff7bce1642050edbb1c3962674f8950"},
    {"frontend.model.ort", 23344ull, "5121b561417b638afce0c6c31b760e37c93cf97f80d9b0031aad1fe7b6f25d61"},
    {"frontend.weights.ort", 2093464ull, "217da24ac6f522ebf02da8ef288e77d1ac68d50d4a6821433182e4fbf4204bbd"},
    {"encoder.ort", 7675440ull, "a8414e1a5dedf9f2093d7680601dd8a9b0433e7020260eafe0e370ead91134ca"},
    {"adapter.ort", 1319664ull, "22ecc949e146c49667fda28d102d4e30749a107dc88a396292aa8f277ef1347c"},
    {"cross_kv.ort", 1287544ull, "143a36667b8d05fd9d04e8c337b7ee121f37ef299aea6b3d82bdb3d3401950b4"},
    {"decoder_kv.ort", 32583720ull, "8852553f312adb6c9aa4d17418015049b30f412209ee569d336548c0044627de"},
    {"tokenizer.bin", 249974ull, "6884b35fd6377d4c4d32336a0bc152f36b64d1e45b6503683cdc238250a8472d"},
};
constexpr Pinned kSmall[] = {
    {"streaming_config.json", 512ull, "26f02b6afb22d60871a5efd85c3d38e569cc0ddb6c5eb6e93d3260152ae8a47a"},
    {"frontend.model.ort", 26944ull, "09b1210ae30dc5f0f3e45f0ebab914c254741323114f53fbbe5ae62cca35058f"},
    {"frontend.weights.ort", 7769464ull, "7ef97521bd4bad3928f5bb6808586f4fcc6e92bd5990394112eed7d4052ec338"},
    {"encoder.ort", 44148576ull, "2d4d973e91e8aca08c51e7e7efa28a46ab265b63d809d5294d18b86bcd85b993"},
    {"adapter.ort", 2870368ull, "c665f742364febad597cc9ac1e0b341ffbee0e24a1466e2f3bde95e6e4771762"},
    {"cross_kv.ort", 5356536ull, "e2d3417144e9514055ebfefe8dcc4c0a55a55adcb8530435844c75c53e352bf6"},
    {"decoder_kv.ort", 81878600ull, "1a05465b1dd955858dfcbee039c0020fb5dd982b0f5094c34e61735d518d771b"},
    {"tokenizer.bin", 249974ull, "6884b35fd6377d4c4d32336a0bc152f36b64d1e45b6503683cdc238250a8472d"},
};
constexpr Pinned kMedium[] = {
    {"streaming_config.json", 513ull, "28e83b7a28e91472692a035e0dae3116422ae43aeb2bef5ed822c44ce89b88af"},
    {"frontend.model.ort", 28720ull, "95768855c70c8251eeecc05fedf69999da1b8ab16f605c9f457fd3354b0ad6b5"},
    {"frontend.weights.ort", 11889560ull, "5ac941f490cbe035b335b99a414cc393d62d4c6f9f2423495b286870d271d709"},
    {"encoder.ort", 94705376ull, "12915e76ebac7dd287c5ea63965d06103a53ba1ce242a4a34f318f3958c60c37"},
    {"adapter.ort", 3651296ull, "3f2a287def57cc094367a0eec3c4f5fc36a32ec420e86764b696920991b20281"},
    {"cross_kv.ort", 11643776ull, "642f6e21cd305be79342207c6f9e6b681d469d55bc48c72b27b84846fb71fd1e"},
    {"decoder_kv.ort", 146972408ull, "193bb366492b74fc4ad338c6778e8d8eb916aaa11b5aa264f9057f4db7759486"},
    {"tokenizer.bin", 249974ull, "6884b35fd6377d4c4d32336a0bc152f36b64d1e45b6503683cdc238250a8472d"},
};
// What plugin/VoiceModel needs from llama.cpp's CPU build: llama.dll, what it imports (ggml, ggml-base, which imports
// libomp) and the CPU backends ggml_backend_load_all_from_path picks from; not its tools, mtmd or the RPC backend.
constexpr Pinned kLlama[] = {
    {"llama.dll", 3835392ull, ""},
    {"ggml.dll", 78848ull, ""},
    {"ggml-base.dll", 832512ull, ""},
    {"libomp.dll", 768000ull, ""},
    {"ggml-cpu-alderlake.dll", 1442816ull, ""},
    {"ggml-cpu-cannonlake.dll", 1638400ull, ""},
    {"ggml-cpu-cascadelake.dll", 1611776ull, ""},
    {"ggml-cpu-cooperlake.dll", 1621504ull, ""},
    {"ggml-cpu-haswell.dll", 1447424ull, ""},
    {"ggml-cpu-icelake.dll", 1618432ull, ""},
    {"ggml-cpu-ivybridge.dll", 1328640ull, ""},
    {"ggml-cpu-piledriver.dll", 1321472ull, ""},
    {"ggml-cpu-sandybridge.dll", 1319424ull, ""},
    {"ggml-cpu-sapphirerapids.dll", 1897472ull, ""},
    {"ggml-cpu-skylakex.dll", 1631744ull, ""},
    {"ggml-cpu-sse42.dll", 944128ull, ""},
    {"ggml-cpu-x64.dll", 936448ull, ""},
    {"ggml-cpu-zen4.dll", 1627648ull, ""},
    {"LICENSE-LLVM-OpenMP", 19741ull, ""},
};

template <std::size_t N>
Part ModelsPart(char const* size, Pinned const (&files)[N], std::string name, std::string description) {
    Part p;
    p.id = std::string("models-") + size;
    p.name = std::move(name);
    p.description = std::move(description);
    p.origin = "Hugging Face (moonshine-ai/moonshine-voice-assets)";
    p.licence = "MIT (Moonshine AI)";
    for (Pinned const& f : files) {
        Source s;
        std::string const path = std::string(size) + "-streaming-en/quantized_26_08_21/" + f.name;
        s.url = kModelsUrl + path;
        s.mirror = kModelsMirror + path;
        s.size = f.size;
        s.sha256 = f.sha256;
        s.files.push_back({"", std::string(kModelsDir) + "/" + size + "-streaming-en/" + f.name, f.size, f.sha256});
        p.sources.push_back(std::move(s));
    }
    return p;
}

std::string Lower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool PlainName(std::string_view name) {
    return !name.empty() && name.find_first_of("\\/:*?\"<>|") == std::string_view::npos && name.find("..") == std::string_view::npos;
}

bool HexSha(std::string_view s) {
    return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}

Outcome Finish(Transaction const& tx, bool ok) {
    Outcome out;
    out.ok = ok && tx.Errors().empty();
    out.log = tx.Log();
    out.errors = tx.Errors();
    return out;
}

Outcome Error(std::string message) {
    Outcome out;
    out.log.push_back("error: " + message);
    out.errors.push_back(std::move(message));
    return out;
}

// The asset's name as shown in progress and errors.
std::string SourceName(std::string_view url) {
    url = url.substr(0, url.find_first_of("?#"));
    return std::string(url.substr(url.rfind('/') + 1));
}

Layout SharedLayout() {
    return {mevr::voice::assets::SharedDir(), GameId::LE1, true};
}

std::vector<Transaction> LegacyStores(Layout const& layout) {
    std::vector<Transaction> stores;
    for (GameId const game : kAllGames) {
        Transaction tx({layout.root, game});
        if (tx.Load() && tx.Exists()) stores.push_back(std::move(tx));
    }
    return stores;
}

std::string StoredPath(Transaction const& tx, FileSpec const& file) {
    return tx.Where().sharedContent ? file.target : Target(tx.Where(), file.target);
}

FileEntry const* StoredFile(Transaction const& tx, std::string_view part, FileSpec const& file) {
    auto const path = StoredPath(tx, file);
    FileEntry const* entry = tx.Data().Find(path);
    if (entry == nullptr || entry->content != ContentTag(part) || entry->sha256.empty() ||
        (!file.sha256.empty() && entry->sha256 != file.sha256)) {
        return nullptr;
    }
    std::error_code ec;
    auto const bytes = fs::file_size(tx.Where().Full(path), ec);
    return !ec && bytes != 0 && bytes == (file.size != 0 ? file.size : entry->size) ? entry : nullptr;
}

template <typename Predicate>
bool AllFiles(Part const& part, Predicate const& present) {
    if (part.id == "llm-model") return present(FileSpec{"", kLlmModel});
    return std::all_of(part.sources.begin(), part.sources.end(), [&](Source const& src) {
        return std::all_of(src.files.begin(), src.files.end(), present);
    });
}

bool GameRunning(Layout const& layout) {
    return std::any_of(kAllGames.begin(), kAllGames.end(),
        [&](GameId game) { return detect::GameRunningIn(layout.root, game); });
}

struct LibraryLock {
    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"Local\\MEVR_VoiceLibrary");
    DWORD state = mutex ? WaitForSingleObject(mutex, 0) : WAIT_FAILED;
    explicit operator bool() const { return state == WAIT_OBJECT_0 || state == WAIT_ABANDONED; }
    ~LibraryLock() { if (*this) ReleaseMutex(mutex); if (mutex) CloseHandle(mutex); }
};

} // namespace

std::string Dir(Layout const& layout) {
    return layout.Paths().asi + "/voice";
}

std::string Target(Layout const& layout, std::string_view inVoiceDir) {
    return Dir(layout) + "/" + std::string(inVoiceDir);
}

std::string Dll(Layout const& layout) {
    return Target(layout, kDllName);
}

std::vector<Part> const& Catalogue() {
    static std::vector<Part> const kParts = [] {
        std::vector<Part> parts;
        Part recognizer;
        recognizer.id = "recognizer";
        recognizer.name = "Speech recognizer runtime";
        recognizer.description = "ONNX Runtime, which Moonshine Voice's recognizer runs on (taken out of Moonshine Voice's Windows release)";
        recognizer.origin = "GitHub (moonshine-ai/moonshine, release v0.1.5)";
        recognizer.licence = "MIT (Moonshine AI; ONNX Runtime: Microsoft)";
        Source moonshine;
        moonshine.url = kMoonshineUrl;
        moonshine.size = 26109939ull;
        moonshine.sha256 = "97c1987e8e1cd77bb5fe3b12ce5aad5172637107e1dfda112ea9b21bac8f4b65";
        moonshine.archive = Archive::TarGz;
        moonshine.files.push_back({"moonshine-voice-windows-x86_64/lib/onnxruntime.dll", kOnnxRuntime, 14186016ull,
            "dec964ab1ee36cc9b0ae247d13b376627992fc57dec0454354017ab8fd84f1ea"});
        recognizer.sources.push_back(std::move(moonshine));
        parts.push_back(std::move(recognizer));
        parts.push_back(ModelsPart("tiny", kTiny, "Recognizer model (tiny)",
            "Moonshine's tiny streaming English model: the one the mod uses ([Voice] model = tiny), the fastest beside the game"));
        parts.push_back(ModelsPart("small", kSmall, "Recognizer model (small)",
            "More accurate, slower partials beside the game; used with [Voice] model = small in the mod's settings.ini"));
        parts.push_back(ModelsPart("medium", kMedium, "Recognizer model (medium)",
            "The most accurate, the slowest; used with [Voice] model = medium in the mod's settings.ini"));
        Part runtime;
        runtime.id = "llm-runtime";
        runtime.name = "Model tier runtime";
        runtime.description = "llama.cpp's CPU build, which runs the fine-tuned model";
        runtime.origin = "GitHub (ggml-org/llama.cpp, release b12128)";
        runtime.licence = "MIT (the ggml authors; LLVM OpenMP: Apache-2.0 with LLVM exceptions)";
        Source llama;
        llama.url = kLlamaUrl;
        llama.size = 24730477ull;
        llama.sha256 = "2864bc950fe1681f1867ebc1bf0d6a66d18cc5561b29c285b4504787145bd7b7";
        llama.archive = Archive::Zip;
        for (Pinned const& f : kLlama) {
            llama.files.push_back({f.name, std::string(kLlmDir) + "/" + f.name, f.size, f.sha256});
        }
        runtime.sources.push_back(std::move(llama));
        parts.push_back(std::move(runtime));
        Part model;
        model.id = "llm-model";
        model.name = "Fine-tuned order model";
        model.description = "Qwen3-0.6B fine-tuned on squad orders: it reads the wordings the rules aren't sure of";
        model.origin = "GitHub (this mod's release " + std::string(kModelTag) + ")";
        model.licence = "Apache-2.0 (Qwen3-0.6B by the Qwen team; our fine-tune under the same terms)";
        model.modelSize = 639446880ull;
        parts.push_back(std::move(model));
        return parts;
    }();
    return kParts;
}

Part const* Find(std::string_view id) {
    for (Part const& p : Catalogue()) {
        if (p.id == id) {
            return &p;
        }
    }
    return nullptr;
}

std::string ContentTag(std::string_view partId) {
    return std::string(kContent) + "/" + std::string(partId);
}

std::vector<std::string> PartsFor(Choices const& c) {
    std::vector<std::string> parts{"recognizer", "models-tiny"};
    if (c.smallModels) {
        parts.push_back("models-small");
    }
    if (c.mediumModels) {
        parts.push_back("models-medium");
    }
    if (c.llm) {
        parts.push_back("llm-runtime");
        parts.push_back("llm-model");
    }
    return parts;
}

Sizes SizesFor(std::vector<std::string> const& parts, std::uint64_t modelSize) {
    Sizes s;
    for (std::string const& id : parts) {
        Part const* p = Find(id);
        if (p == nullptr) {
            continue;
        }
        if (p->id == "llm-model") {
            std::uint64_t const size = modelSize != 0 ? modelSize : p->modelSize;
            s.download += size;
            s.disk += size;
            continue;
        }
        for (Source const& src : p->sources) {
            s.download += src.size;
            for (FileSpec const& f : src.files) {
                s.disk += f.size;
            }
        }
    }
    return s;
}

// ---- The model's release ---------------------------------------------------------------------------------------------

ModelSource ReadModelSource(fs::path const& setupIni) {
    mevr::ini::Loaded const doc = mevr::ini::Read(setupIni);
    auto read = [&](std::string_view section, std::string_view key) {
        std::string text;
        if (auto const sit = doc.file.find(section); sit != doc.file.end()) {
            if (auto const kit = sit->second.find(key); kit != sit->second.end()) {
                text = kit->second;
            }
        }
        while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) {
            text.pop_back();
        }
        return text;
    };
    ModelSource m;
    m.repo = read("Voice", "modelRepo");
    if (m.repo.empty()) {
        m.repo = read("Update", "repo");
    }
    if (m.repo.empty()) {
        m.repo = updates::kDefaultRepo;
    }
    if (std::string const tag = read("Voice", "modelTag"); !tag.empty()) {
        m.tag = tag;
    }
    if (std::string const asset = read("Voice", "modelAsset"); !asset.empty()) {
        m.asset = asset;
    }
    m.url = read("Voice", "modelUrl");
    m.sha256 = Lower(read("Voice", "modelSha256"));
    if (!HexSha(m.sha256)) {
        m.sha256.clear();
    }
    std::string const size = read("Voice", "modelSize");
    m.size = size.empty() || size.find_first_not_of("0123456789") != std::string::npos ? 0 : std::stoull(size);
    // The release's pin (install/Downloads: payload\downloads.json, or ASI\downloads.json next to the game's copy of Setup):
    // a direct download checked against its size and SHA-256, no listing asked. An ini that names its own model wins.
    if (m.url.empty() && m.sha256.empty()) {
        if (auto const list = downloads::ForSetup(setupIni.parent_path()); list && list->voiceModel &&
            list->voiceModel->tag == m.tag && list->voiceModel->name == m.asset) {
            if (std::string const url = downloads::Url(m.repo, *list->voiceModel); !url.empty()) {
                m.url = url;
                m.sha256 = list->voiceModel->sha256;
                m.size = list->voiceModel->size;
            }
        }
    }
    return m;
}

std::string ReleaseByTagApi(std::string_view repoUrl, std::string_view tag) {
    std::string api = updates::LatestReleaseApi(repoUrl);
    constexpr std::string_view kLatest = "/releases/latest";
    bool const plainTag = !tag.empty() && tag.size() <= 100 &&
        std::all_of(tag.begin(), tag.end(), [](char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == '.'; });
    if (api.empty() || !plainTag || api.size() < kLatest.size()) {
        return {};
    }
    api.resize(api.size() - kLatest.size());
    return api + "/releases/tags/" + std::string(tag);
}

std::optional<Source> ModelFromRelease(std::string_view releaseJson, std::string_view assetName, std::string* why) {
    auto say = [why](std::string text) {
        if (why != nullptr) {
            *why = std::move(text);
        }
        return std::nullopt;
    };
    auto const release = json::Parse(releaseJson);
    if (!release || !release->IsObject()) {
        return say("GitHub's answer wasn't a release");
    }
    for (json::Value const& asset : release->Get("assets").Items()) {
        if (asset.String("name") != assetName) {
            continue;
        }
        Source s;
        s.url = asset.String("browser_download_url");
        s.size = static_cast<std::uint64_t>(asset.Number("size", 0));
        if (s.url.rfind("https://github.com/", 0) != 0) {
            return say("its download isn't on github.com");
        }
        std::string const digest = Lower(asset.String("digest"));
        if (digest.size() == 71 && digest.rfind("sha256:", 0) == 0 && HexSha(std::string_view(digest).substr(7))) {
            s.sha256 = digest.substr(7);
        }
        s.files.push_back({"", kLlmModel, s.size, s.sha256});
        return s;
    }
    std::string const tag = release->String("tag_name");
    return say("the release" + (tag.empty() ? std::string() : " " + tag) + " has no file called " + std::string(assetName) + " yet");
}

ModelLookup FindModel(ModelSource const& from) {
    ModelLookup out;
    if (!from.url.empty()) {
        if (from.url.rfind("https://", 0) != 0) {
            out.error = "[Voice] modelUrl in MEVR-Setup.ini isn't an https:// address";
            return out;
        }
        Source s;
        s.url = from.url;
        s.size = from.size;
        s.sha256 = from.sha256;
        s.files.push_back({"", kLlmModel, from.size, from.sha256});
        out.source = std::move(s);
        return out;
    }
    std::string const api = ReleaseByTagApi(from.repo, from.tag);
    if (api.empty() || !PlainName(from.asset)) {
        out.error = "MEVR-Setup.ini's [Voice] modelRepo, modelTag or modelAsset isn't a GitHub repository page, a release tag and a file name";
        return out;
    }
    http::Response const r = http::Get(api);
    if (r.status == 0) {
        out.error = "Couldn't reach GitHub: " + r.error;
    } else if (r.rateLimited) {
        out.error = "GitHub's limit for requests without an account is reached for now (60 an hour): try again later";
    } else if (r.status == 404) {
        out.notPublished = true;
        out.error = "The fine-tuned model isn't published yet (no release " + from.tag + " at " + from.repo + ")";
    } else if (r.status != 200) {
        out.error = "GitHub answered HTTP " + std::to_string(r.status);
    } else if (!r.error.empty()) {
        out.error = "Couldn't read GitHub's answer: " + r.error;
    } else {
        std::string why;
        out.source = ModelFromRelease(r.body, from.asset, &why);
        if (!out.source) {
            out.notPublished = why.find("has no file") != std::string::npos;
            out.error = (out.notPublished ? "The fine-tuned model isn't published yet: " : "The fine-tuned model's download wasn't found: ") + why;
        }
    }
    return out;
}

// ---- What's installed ------------------------------------------------------------------------------------------------

bool State::Has(std::string_view part) const {
    return std::find(parts.begin(), parts.end(), part) != parts.end();
}

bool State::Complete(std::string_view part) const {
    return std::find(complete.begin(), complete.end(), part) != complete.end();
}

bool State::Reusable(std::string_view part) const {
    return std::find(reusable.begin(), reusable.end(), part) != reusable.end();
}

State ReadState(Layout const& layout) {
    State s;
    std::error_code ec;
    s.dll = fs::is_regular_file(layout.Full(Dll(layout)), ec);
    Transaction shared(SharedLayout());
    bool const haveShared = !shared.Where().root.empty() && shared.Load() && shared.Exists();
    auto const legacy = LegacyStores(layout);
    auto collect = [&](Transaction const& tx) {
        for (FileEntry const& f : tx.Data().files) {
            if (f.content.starts_with("voice/")) {
                std::string const part = f.content.substr(6);
                if (!s.Has(part)) s.parts.push_back(part);
            }
        }
        auto const damaged = tx.VerifyContent(kContent, false);
        s.damaged.insert(s.damaged.end(), damaged.begin(), damaged.end());
        s.recorded |= std::any_of(tx.Data().packs.begin(), tx.Data().packs.end(), [](PackRecord const& p) { return p.id == kContent; });
    };
    if (haveShared) collect(shared);
    for (auto const& tx : legacy) collect(tx);
    for (Part const& part : Catalogue()) {
        auto inShared = [&](FileSpec const& file) {
            return haveShared && StoredFile(shared, part.id, file) != nullptr;
        };
        if (AllFiles(part, inShared)) {
            s.complete.push_back(part.id);
        } else if (AllFiles(part, [&](FileSpec const& file) {
            return inShared(file) || std::any_of(legacy.begin(), legacy.end(),
                [&](Transaction const& tx) { return StoredFile(tx, part.id, file) != nullptr; });
        })) {
            s.reusable.push_back(part.id);
        }
    }
    return s;
}

fs::path DownloadDir() {
    fs::path const local = LocalDataDir();
    return local.empty() ? fs::path() : local / L"downloads" / L"voice";
}

namespace {

// Takes `files` out of `archive` into `dir` with Windows' tar.exe (bsdtar reads gzip and zip). "" or an error.
std::string Unpack(fs::path const& archive, fs::path const& dir, std::vector<FileSpec> const& files, std::atomic<bool> const* cancel) {
    wchar_t system[MAX_PATH]{};
    GetSystemDirectoryW(system, MAX_PATH);
    fs::path const tar = fs::path(system) / L"tar.exe";
    std::error_code ec;
    if (!fs::exists(tar, ec)) {
        return "Windows' tar.exe isn't on this PC (Windows 10 1803 or later has it): can't unpack " + detect::Utf8(archive.filename().wstring());
    }
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    std::wstring command = packs::QuoteArg(tar.wstring()) + L" -xf " + packs::QuoteArg(archive.wstring()) + L" -C " + packs::QuoteArg(dir.wstring());
    for (FileSpec const& f : files) {
        command += L" " + packs::QuoteArg(detect::Wide(f.member));
    }
    std::string lastLine;
    int const code = packs::RunHidden(command, dir, [&](std::string_view text) {
        if (!text.empty()) {
            lastLine = std::string(text);
        }
    }, cancel);
    if (code != 0) {
        return std::format("tar.exe couldn't unpack {} (exit code {}{}{})", detect::Utf8(archive.filename().wstring()), code,
            lastLine.empty() ? "" : ": ", lastLine);
    }
    return {};
}

struct Job {
    std::string part;
    Source source;
};

struct Scratch {
    fs::path root = DownloadDir();
    fs::path dir = root / std::to_wstring(GetCurrentProcessId());

    ~Scratch() {
        if (root.empty()) return;
        std::error_code ec;
        fs::remove_all(dir, ec);
        fs::remove(root, ec);
        fs::remove(root.parent_path(), ec);
    }
};

bool ReadyOrImport(Transaction& tx, std::vector<Transaction> const& legacy, fs::path const& scratch, std::string const& part, FileSpec const& file,
    std::function<void(Step const&)> const& progress, int percent) {
    if (auto const* entry = StoredFile(tx, part, file); entry && Sha256File(tx.Where().Full(file.target)) == entry->sha256) {
        return true;
    }
    for (Transaction const& origin : legacy) {
        auto const* entry = StoredFile(origin, part, file);
        if (entry == nullptr) continue;
        auto const from = origin.Where().Full(entry->path);
        if (progress) progress({"Sharing existing voice file " + detect::Utf8(from.filename().wstring()), percent});
        auto const staged = scratch / L"existing-voice-file";
        std::error_code ec;
        fs::create_directories(scratch, ec);
        if (ec || !fs::copy_file(from, staged, fs::copy_options::overwrite_existing, ec) || Sha256File(staged) != entry->sha256) continue;
        if (!tx.PlaceIn(staged, file.target, entry->sha256, ContentTag(part))) return false;
        tx.Note("reused " + file.target + " from " + origin.Where().Game().name);
        return true;
    }
    return false;
}

bool SaveVoiceRecord(Transaction& tx) {
    auto& packs = tx.Data().packs;
    std::erase_if(packs, [](PackRecord const& p) { return p.id == kContent; });
    packs.push_back({kContent, kName, "download", NowIso()});
    return tx.Save();
}

bool IsModel(std::string_view part) {
    return part == "models-tiny" || part == "models-small" || part == "models-medium" || part == "llm-model";
}

Outcome InstallParts(Layout const& layout, std::optional<Payload> const& payload, std::vector<std::string> wanted, bool allowMissingOrderModel,
    ModelSource const& model, std::function<void(Step const&)> const& progress, std::atomic<bool> const* cancel) {
    if (!layout.Game().voice || !detect::IsGameRoot(layout.root)) {
        return Error("Choose a Mass Effect Legendary Edition game folder first.");
    }
    if (GameRunning(layout)) {
        return Error("Close Mass Effect and its launcher before changing the shared voice files.");
    }
    auto const sharedLayout = SharedLayout();
    if (sharedLayout.root.empty()) {
        return Error("Couldn't find the local app data folder for the shared voice library");
    }
    LibraryLock const lock;
    if (!lock) {
        return Error("Another Setup is using the shared voice library. Try again when it finishes.");
    }
    Transaction tx(sharedLayout);
    if (!tx.Load()) return Finish(tx, false);
    auto step = [&](std::string text, int percent) {
        if (progress) progress({std::move(text), percent});
    };
    std::error_code ec;
    if (!fs::is_regular_file(layout.Full(Dll(layout)), ec)) {
        if (!payload || !payload->HasVoice()) {
            return Error("MEVR-Voice.dll is missing. Install or repair MEVR using Setup from the full release.");
        }
        if (!detect::CanWrite(layout.Win64())) {
            return Error("Can't write to the game's folder: restart Setup as administrator");
        }
        Transaction game(layout);
        if (!game.Load() || !game.CopyIn(payload->VoiceDll(), Dll(layout))) return Finish(game, false);
    }
    step("Checking the shared voice library", 0);
    auto const legacy = LegacyStores(layout);
    Scratch const scratch;
    auto const& downloadDir = scratch.dir;
    auto ready = [&](std::string const& part, FileSpec const& file) {
        return ReadyOrImport(tx, legacy, downloadDir, part, file, progress, 0);
    };
    // The model first: if it isn't published yet, its runtime isn't worth fetching either.
    std::optional<Source> modelSource;
    std::string modelError;
    if (std::find(wanted.begin(), wanted.end(), "llm-model") != wanted.end()) {
        if (!ready("llm-model", FileSpec{"", kLlmModel, model.size, model.sha256})) {
            step("Looking for the fine-tuned model on GitHub", 0);
            ModelLookup const found = FindModel(model);
            if (!found.source) {
                if (!allowMissingOrderModel || !found.notPublished) {
                    modelError = found.error;
                } else {
                    tx.Note(found.error + ". Install voice orders with the built-in rules and retry the order model later.");
                }
                std::erase(wanted, std::string("llm-model"));
                std::erase(wanted, std::string("llm-runtime"));
            } else {
                modelSource = found.source;
            }
        }
    }
    // What has to be fetched: every source of a wanted part with a file missing, another size or another SHA-256.
    std::vector<Job> jobs;
    for (std::string const& id : wanted) {
        Part const* part = Find(id);
        std::vector<Source> sources = part->sources;
        if (id == "llm-model" && modelSource) {
            sources = {*modelSource};
        }
        for (Source const& src : sources) {
            bool const complete = std::all_of(src.files.begin(), src.files.end(), [&](FileSpec const& f) {
                return ready(id, f);
            });
            if (!complete) {
                jobs.push_back({id, src});
            }
        }
    }
    std::uint64_t total = 0;
    for (Job const& j : jobs) {
        total += j.source.size;
    }
    std::uint64_t done = 0;
    if (!tx.Errors().empty()) return Finish(tx, false);
    bool ok = true;
    for (Job const& job : jobs) {
        if (cancel != nullptr && cancel->load()) {
            tx.Fail("stopped: what's downloaded so far stays installed; Install again fetches the rest");
            ok = false;
            break;
        }
        Part const* part = Find(job.part);
        std::string const sourceName = SourceName(job.source.url);
        fs::path const file = downloadDir / detect::Wide(job.part + "-" + sourceName);
        std::string const name = detect::Utf8(file.filename().wstring());
        auto percentFor = [total](std::uint64_t received) {
            return total == 0 ? 0 : static_cast<int>(std::min<std::uint64_t>(99, received * 100 / total));
        };
        auto report = [&](http::Progress const& p) {
            std::uint64_t const received = done + p.received;
            std::uint64_t const expected = job.source.size != 0 ? total : total + p.total;
            step(std::format("Downloading {} ({}) · {}", part->name, sourceName,
                expected == 0 ? http::SizeText(received) : http::SizeText(received) + " of " + http::SizeText(expected)), percentFor(received));
        };
        report({});
        http::Expect const expected{job.source.size, job.source.sha256};
        std::string error = http::Download(job.source.url, file, report, cancel, expected);
        if (!error.empty() && !job.source.mirror.empty() && (cancel == nullptr || !cancel->load())) {
            step("Trying the Moonshine download server for " + sourceName, percentFor(done));
            std::string const mirrorError = http::Download(job.source.mirror, file, report, cancel, expected);
            if (mirrorError.empty()) {
                tx.Note("downloaded " + sourceName + " from the Moonshine download server");
                error.clear();
            } else {
                error = "Hugging Face: " + error + ". Moonshine: " + mirrorError;
            }
        }
        if (!error.empty()) {
            tx.Fail(std::format("{} ({}): {}", part->name, sourceName, error));
            ok = false;
            break;
        }
        done += job.source.size;
        std::string const sha = job.source.sha256.empty() ? Sha256File(file) : job.source.sha256;
        tx.Note(std::format("downloaded {} ({}{})", name, http::SizeText(fs::file_size(file, ec)),
            job.source.sha256.empty() ? ", no sum to check it against" : ", its SHA-256 checked"));
        if (job.source.archive == Archive::None) {
            ok = tx.PlaceIn(file, job.source.files.front().target, sha, ContentTag(job.part));
        } else {
            step("Unpacking " + sourceName, percentFor(done));
            fs::path const dir = downloadDir / detect::Wide("unpack-" + job.part);
            std::string const unpackError = Unpack(file, dir, job.source.files, cancel);
            if (!unpackError.empty()) {
                tx.Fail(unpackError);
                ok = false;
                break;
            }
            for (FileSpec const& f : job.source.files) {
                fs::path const out = dir / fs::path(detect::Wide(f.member)).make_preferred();
                std::uintmax_t const size = fs::file_size(out, ec);
                if (ec || (f.size != 0 && size != f.size)) {
                    tx.Fail(std::format("{} in {} isn't the expected file (size {})", f.member, name, ec ? std::string("missing") : std::to_string(size)));
                    ok = false;
                    break;
                }
                std::string const fileSha = Sha256File(out);
                if (!f.sha256.empty() && fileSha != f.sha256) {
                    tx.Fail(f.member + " in " + name + " isn't the expected file (another SHA-256)");
                    ok = false;
                    break;
                }
                if (!tx.PlaceIn(out, f.target, fileSha, ContentTag(job.part))) {
                    ok = false;
                    break;
                }
            }
            fs::remove_all(dir, ec);
            if (ok) {
                fs::remove(file, ec);
            }
        }
        if (!ok) {
            break;
        }
    }
    if (ok && (!tx.Data().files.empty() || modelError.empty())) {
        ok = SaveVoiceRecord(tx);
        if (ok && modelError.empty()) {
            step("Voice download complete", 100);
            tx.Note("Selected voice files are installed.");
        }
    }
    if (!modelError.empty()) {
        tx.Fail(modelError);
    }
    return Finish(tx, ok);
}

Outcome RemoveParts(Layout const& layout, std::vector<std::string> const& parts) {
    if (!layout.Game().voice || !detect::IsGameRoot(layout.root)) {
        return Error("Choose a Mass Effect Legendary Edition game folder first.");
    }
    if (GameRunning(layout)) {
        return Error("Close Mass Effect and its launcher before changing the shared voice files.");
    }
    LibraryLock const lock;
    if (!lock) {
        return Error("Another Setup is using the shared voice library. Try again when it finishes.");
    }
    Transaction shared(SharedLayout());
    if (!shared.Where().root.empty() && !shared.Load()) return Finish(shared, false);
    auto stores = LegacyStores(layout);
    if (shared.Exists()) stores.push_back(std::move(shared));

    Outcome out;
    out.ok = true;
    for (Transaction& tx : stores) {
        for (std::string const& part : parts) {
            out.ok = tx.RemoveContent(part) && out.ok;
        }
        if (std::none_of(tx.Data().files.begin(), tx.Data().files.end(), [](FileEntry const& f) { return f.content.starts_with("voice/"); })) {
            std::erase_if(tx.Data().packs, [](PackRecord const& p) { return p.id == kContent; });
            out.ok = tx.Save() && out.ok;
        }
        out.log.insert(out.log.end(), tx.Log().begin(), tx.Log().end());
        out.errors.insert(out.errors.end(), tx.Errors().begin(), tx.Errors().end());
    }
    return out;
}

} // namespace

Outcome ImportLegacy(Layout const& layout, std::function<void(Step const&)> const& progress, std::atomic<bool> const* cancel) {
    auto const shared = SharedLayout();
    if (shared.root.empty()) return Error("Couldn't find the local app data folder for the shared voice library");
    LibraryLock const lock;
    if (!lock) return Error("Another Setup is using the shared voice library. Try again when it finishes.");

    auto const reusable = ReadState(layout).reusable;
    Transaction tx(shared);
    if (reusable.empty()) return Finish(tx, true);
    if (!tx.Load()) return Finish(tx, false);
    auto const legacy = LegacyStores(layout);
    Scratch const scratch;
    for (std::size_t i = 0; i < reusable.size(); ++i) {
        Part const& part = *Find(reusable[i]);
        bool const complete = AllFiles(part, [&](FileSpec const& file) {
            return !(cancel && cancel->load()) && ReadyOrImport(tx, legacy, scratch.dir, part.id, file, progress,
                static_cast<int>(i * 100 / reusable.size()));
        });
        if (cancel && cancel->load()) return Error("Sharing existing voice files was cancelled.");
        if (!complete) tx.Fail("Couldn't share " + part.name + ". Download it from Optional content to replace missing or changed files.");
    }
    bool const saved = tx.Data().files.empty() || SaveVoiceRecord(tx);
    if (saved && tx.Errors().empty() && progress) progress({"Existing voice models are shared", 100});
    return Finish(tx, saved);
}

Outcome Install(Layout const& layout, std::optional<Payload> const& payload, Choices const& choices, ModelSource const& model,
    std::function<void(Step const&)> const& progress, std::atomic<bool> const* cancel) {
    return InstallParts(layout, payload, PartsFor(choices), true, model, progress, cancel);
}

Outcome InstallModel(Layout const& layout, std::optional<Payload> const& payload, std::string_view part, ModelSource const& model,
    std::function<void(Step const&)> const& progress, std::atomic<bool> const* cancel) {
    if (!IsModel(part)) {
        return Error("Unknown voice model");
    }
    return InstallParts(layout, payload, {part == "llm-model" ? "llm-runtime" : "recognizer", std::string(part)}, false, model, progress, cancel);
}

Outcome Remove(Layout const& layout) {
    return RemoveParts(layout, {kContent});
}

Outcome RemoveModel(Layout const& layout, std::string_view part) {
    if (!IsModel(part)) {
        return Error("Unknown voice model");
    }
    return RemoveParts(layout, part == "llm-model" ? std::vector<std::string>{"voice/llm-model", "voice/llm-runtime"} :
        std::vector<std::string>{ContentTag(part)});
}

Outcome Check(Layout const& layout, bool deep) {
    Transaction shared(SharedLayout());
    if (!shared.Where().root.empty() && !shared.Load()) return Finish(shared, false);
    auto stores = LegacyStores(layout);
    if (shared.Exists()) stores.push_back(std::move(shared));
    Outcome out;
    std::size_t files = 0;
    for (Transaction const& tx : stores) {
        for (FileEntry const& f : tx.Data().files) {
            files += f.content.starts_with("voice/") ? 1 : 0;
        }
        for (auto const& path : tx.VerifyContent(kContent, deep)) {
            out.errors.push_back("missing or changed: " + detect::Utf8(tx.Where().Full(path).wstring()));
            out.log.push_back("error: " + out.errors.back());
        }
    }
    out.ok = out.errors.empty();
    if (files == 0) {
        out.log.push_back("no voice files on record");
    } else if (out.ok) {
        out.log.push_back(std::format("all {} voice files are as installed ({})", files, deep ? "SHA-256 checked" : "sizes checked"));
    } else {
        out.log.push_back("Retry the affected model in Optional content to restore its shared files");
    }
    return out;
}

} // namespace mevr::install::voice
