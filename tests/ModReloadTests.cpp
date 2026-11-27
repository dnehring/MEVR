// SPDX-License-Identifier: MIT
// Exercise the real loader lifecycle with a private dummy source and a Windows system DLL.
// No game, renderer, global runtime configuration or external mod is loaded.
// Also the kept generations (core/ShadowGenerations.hpp): a synthetic PE's CodeView record, the folder rule, the PDB kept
// beside a generation and the cleanup's retention, all in the private test directory.
#include "plugin/ModLoader.cpp"

#include <cstdio>
#include <cstring>
#include <vector>

namespace {
int failures = 0;
unsigned presentChanges = 0, eventChanges = 0, prepares = 0, shutdowns = 0, ticks = 0;
bool allowPrepare = false;
std::vector<std::string> messages;
void Check(bool ok, char const* expression, int line) {
    if (!ok) { ++failures; std::printf("line %d: %s\n", line, expression); }
}
#define CHECK(expression) Check((expression), #expression, __LINE__)
bool Prepare() { ++prepares; return allowPrepare; }

// A minimal PE32+ file: one section holding a debug directory with one CodeView (RSDS) record naming `pdb`.
std::vector<std::uint8_t> SyntheticImage(char const* pdb) {
    std::vector<std::uint8_t> b(0x400, 0);
    auto put16 = [&](std::size_t at, std::uint16_t v) { std::memcpy(&b[at], &v, 2); };
    auto put32 = [&](std::size_t at, std::uint32_t v) { std::memcpy(&b[at], &v, 4); };
    b[0] = 'M'; b[1] = 'Z';
    put32(0x3C, 0x40);
    put32(0x40, 0x00004550u);
    put16(0x46, 1);       // one section
    put16(0x54, 0xF0);    // SizeOfOptionalHeader
    put16(0x58, 0x20B);   // PE32+
    put32(0xC4, 16);      // NumberOfRvaAndSizes
    put32(0xF8, 0x1000);  // the debug directory's RVA (data directory 6)
    put32(0xFC, 28);
    std::size_t const section = 0x58 + 0xF0;
    put32(section + 8, 0x200); put32(section + 12, 0x1000); put32(section + 16, 0x200); put32(section + 20, 0x200);
    std::uint32_t const nameLength = static_cast<std::uint32_t>(std::strlen(pdb));
    put32(0x200 + 12, 2);  // IMAGE_DEBUG_TYPE_CODEVIEW
    put32(0x200 + 16, 24 + nameLength + 1);
    put32(0x200 + 20, 0x1020);
    put32(0x200 + 24, 0x220);
    put32(0x220, 0x53445352u);  // "RSDS"
    for (std::uint8_t i = 0; i < 16; ++i) b[0x224 + i] = static_cast<std::uint8_t>(0x10 + i);
    put32(0x234, 7);  // age
    std::memcpy(&b[0x238], pdb, nameLength);
    return b;
}
void PutBytes(std::filesystem::path const& path, std::vector<std::uint8_t> const& bytes) {
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<char const*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}
void PutText(std::filesystem::path const& path, char const* text) { std::ofstream(path, std::ios::binary) << text; }
void Shutdown() { ++shutdowns; }
void Tick(float) { ++ticks; }
}

namespace mevr::log {
void Write(std::string_view, std::string_view message) { messages.emplace_back(message); }
}
namespace mevr::ini {
std::string Utf8(std::filesystem::path const& path) {
    auto const bytes = path.u8string();
    return {bytes.begin(), bytes.end()};
}
}
namespace mevr::host::present {
void SetCallback(Callback) { ++presentChanges; }
}
namespace mevr::host::process_event {
bool SetCallback(Callback, std::uint32_t) { ++eventChanges; return true; }
}
namespace mevr::host::crash {
void RecordWrite(char const*, void const*, std::uint32_t, std::uint64_t) {}
std::uint64_t BeginScriptCall(ue3::Function*, ue3::Object*) { return 0; }
void EndScriptCall(std::uint64_t) {}
}

int main() {
    // The deliberately invalid DLL must return an error without a Windows loader
    // dialog blocking an unattended test. This changes only this test process.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX | SEM_NOOPENFILEERRORBOX);
    using namespace mevr::host;
    auto const testDir = fs::temp_directory_path() / (L"mevr-mod-reload-test-" + std::to_wstring(GetCurrentProcessId()));
    if (fs::exists(testDir)) { std::puts("private test directory already exists"); return 1; }
    fs::create_directory(testDir);
    gSourcePath = testDir / "candidate.dll";
    gShadowDir = testDir / "shadow";
    fs::create_directory(gShadowDir);
    { std::ofstream source(gSourcePath, std::ios::binary); source << "private invalid DLL fixture"; }
    FILETIME sourceStamp{};
    CHECK(ReadStamp(sourceStamp));
    auto systemModule = [] {
        wchar_t directory[MAX_PATH]{};
        auto const size = GetSystemDirectoryW(directory, MAX_PATH);
        return size > 0 && size < MAX_PATH ? LoadLibraryW((fs::path(directory) / L"version.dll").c_str()) : nullptr;
    };
    HMODULE module = systemModule();
    CHECK(module != nullptr);
    if (!module) { fs::remove_all(testDir); return 1; }
    gMod = {module, {}, &::Tick, &Shutdown, &Prepare};
    // Two stable polls offer the candidate. Refusal leaves both callbacks, old module and
    // loaded stamp untouched, and normal ticks continue between repeated attempts.
    mevr::host::Tick(0.5f);
    CHECK(prepares == 0 && ticks == 1 && gHavePending);
    mevr::host::Tick(0.5f);
    CHECK(prepares == 1 && ticks == 2 && shutdowns == 0);
    CHECK(presentChanges == 0 && eventChanges == 0 && gMod.module == module);
    CHECK(gGeneration == 0 && !SameStamp(gLoadedStamp, sourceStamp));
    mevr::host::Tick(0.5f);
    CHECK(prepares == 2 && ticks == 3 && gGeneration == 0);
    CHECK(messages.size() == 1); // bounded defer log, no per-poll warning flood

    // Native restoration recovers: exactly one ordinary shutdown and one load attempt.
    // Invalid-image loading deliberately fails after the real copy path, avoiding game code.
    allowPrepare = true;
    mevr::host::Tick(0.5f);
    CHECK(prepares == 3 && shutdowns == 1 && ticks == 3);
    CHECK(presentChanges == 1 && eventChanges == 1 && gMod.module == nullptr);
    CHECK(gGeneration == 1 && SameStamp(gLoadedStamp, sourceStamp) && !gHavePending);
    mevr::host::Tick(0.5f);
    CHECK(shutdowns == 1 && gGeneration == 1); // failed image is not repeatedly reloaded

    // An older module without the optional export follows the original unload path.
    module = systemModule(); CHECK(module != nullptr);
    gMod = {module, {}, &::Tick, &Shutdown, nullptr};
    allowPrepare = false;
    CHECK(Unload());
    CHECK(prepares == 3 && shutdowns == 2 && gMod.module == nullptr);

    // Process exit never waits on native restore. The real loader leaves this DLL mapped.
    module = systemModule(); CHECK(module != nullptr);
    gMod = {module, {}, &::Tick, &Shutdown, &Prepare};
    SetProcessExiting();
    CHECK(Unload());
    CHECK(prepares == 3 && shutdowns == 3 && gMod.module == nullptr);
    CHECK(FreeLibrary(module)); // release only the private reference retained by the exit path
    // ---- The kept generations (core/ShadowGenerations.hpp) ----
    {
        using namespace mevr::shadow;
        auto const image = SyntheticImage("candidate_mod.pdb");
        auto const cv = ReadCodeView(image);
        CHECK(cv && cv->pdb == "candidate_mod.pdb" && cv->age == 7);
        CHECK(cv && StoreKey(*cv) == "131211101514171618191A1B1C1D1E1F7");
        CHECK(!ReadCodeView(std::vector<std::uint8_t>(64, 0)));       // not a PE
        auto truncated = image;
        truncated.resize(0x230);                                      // the record cut short
        CHECK(!ReadCodeView(truncated));
        CHECK(FileNameOf("C:\\build\\Release\\x.pdb") == "x.pdb" && FileNameOf("x.pdb") == "x.pdb");
        CHECK(GenerationName("LE3", "20261126-210512", 3) == "LE3MEVR_mod.20261126-210512.g3");
        CHECK(ParseGeneration("LE3MEVR_mod.20261126-210512.g12", "LE3").has_value());
        CHECK(!ParseGeneration("LE3MEVR_mod.20261126-210512.g12", "LE2").has_value());
        CHECK(!ParseGeneration("LE3MEVR_mod.7.dll", "LE3").has_value() && !ParseGeneration("LE3MEVR_mod.2026112-2105120.g1", "LE3").has_value());
        std::vector<std::string> const names{"LE3MEVR_mod.20261126-090000.g1", "LE3MEVR_mod.20261126-090000.g2",
            "LE3MEVR_mod.20261126-090000.g10", "LE3MEVR_mod.20261127-080000.g1", "LE3MEVR_mod.20261127-080000.g2",
            "LE2MEVR_mod.20261120-000000.g1", "notes"};
        auto const gone = ToRemove(names, "LE3", "... at LE3MEVR_mod.20261126-090000.g1.dll+0x1A2B ...");
        // newest 3: 27th g2, 27th g1, 26th g10 (numeric, not textual order); g1 of the 26th is named by a crash report
        CHECK(gone == std::vector<std::string>{"LE3MEVR_mod.20261126-090000.g2"});

        // A generation's PDB kept beside it, by the image's own name for it, and generation.txt.
        fs::path const folder = gShadowDir / GenerationName("LE3", "20261127-080000", 2);
        fs::create_directories(folder);
        fs::path const keptImage = folder / "LE3MEVR_mod.20261127-080000.g2.dll";
        PutBytes(keptImage, image);
        PutText(testDir / "candidate_mod.pdb", "private PDB fixture");
        KeepSymbols(folder, keptImage);
        CHECK(fs::exists(folder / "candidate_mod.pdb") && fs::exists(folder / "generation.txt") && !gPendingPdb);
        // No PDB at the source: asked again for 30 s, then given up with one warning.
        fs::remove(folder / "candidate_mod.pdb");
        fs::remove(testDir / "candidate_mod.pdb");
        KeepSymbols(folder, keptImage);
        CHECK(gPendingPdb.has_value());
        RetryPendingPdb(10.0);
        CHECK(gPendingPdb.has_value());
        PutText(testDir / "candidate_mod.pdb", "private PDB fixture");
        RetryPendingPdb(0.5);                                          // the linker let go: copied
        CHECK(!gPendingPdb && fs::exists(folder / "candidate_mod.pdb"));
        fs::remove(testDir / "candidate_mod.pdb");
        KeepSymbols(folder, keptImage);
        RetryPendingPdb(31.0);
        CHECK(!gPendingPdb);

        // The cleanup: a flat shadow copy of an older host goes, other games' folders stay, the newest three of this game
        // and any a crash report names stay.
        for (auto const& name : names) {
            if (name != "notes") fs::create_directories(gShadowDir / name);
        }
        PutText(gShadowDir / "LE2MEVR_mod.8.dll", "older host's flat copy");
        PutText(testDir / "crash-breadcrumbs.prev.txt", "native stack: LE3MEVR_mod.20261126-090000.g1.dll+0x1A2B");
        PruneShadowDirectory();
        CHECK(!fs::exists(gShadowDir / "LE2MEVR_mod.8.dll"));
        CHECK(!fs::exists(gShadowDir / "LE3MEVR_mod.20261126-090000.g2"));
        CHECK(fs::exists(gShadowDir / "LE3MEVR_mod.20261126-090000.g1") && fs::exists(gShadowDir / "LE3MEVR_mod.20261126-090000.g10"));
        CHECK(fs::exists(gShadowDir / "LE3MEVR_mod.20261127-080000.g2") && fs::exists(gShadowDir / "LE2MEVR_mod.20261120-000000.g1"));
        CHECK(fs::exists(folder / "candidate_mod.pdb"));
    }
    // The failed load above left no folder behind.
    CHECK(!fs::exists(gShadowDir / mevr::shadow::GenerationName("LE3", "00000000-000000", 1)));

    fs::remove_all(testDir);
    return failures;
}
