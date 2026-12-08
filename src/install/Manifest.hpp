// SPDX-License-Identifier: MIT
#pragma once

#include "core/Json.hpp"
#include "install/Game.hpp"
#include "install/Ini.hpp"
#include "install/Toc.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// What the setup app changed in a game folder (research/33): MEVR-install.json next to the ASI, with a backup of
// every file it replaced, so Uninstall puts the game back exactly. Paths are relative to the game root (the
// "Mass Effect Legendary Edition" folder), with forward slashes.
//
//   added    a file that wasn't there: deleted on uninstall
//   replaced a file that was there: its original is in the backup folder, put back on uninstall
//   renamed  `from` was renamed to `path` (the game's bink2w64.dll to bink2w64_original.dll): renamed back
//   edited   an ini file's keys (ini::Edit): reverted key by key, only where the player hasn't changed them since
//   toc      entries of PCConsoleTOC.bin (install/Toc, the cockpit's package): each taken out again, or its size put back
//
// `userData` files (Halcyon's MELEVR.ini, the mod's LE1MEVR.ini and logs, recorded at install although the mod writes
// them later) hold the player's settings: uninstall keeps them unless asked to remove everything.
namespace mevr::install {

// One entry we set in PCConsoleTOC.bin.
struct TocEdit {
    std::string name;                    // "BioGame\CookedPCConsole\BIOG_MEVR_Cockpit.pcc"
    std::optional<std::uint32_t> before;  // its size before us; none: we added it
    std::uint32_t after = 0;             // the size we wrote
    std::optional<toc::Digest> beforeDigest{}, afterDigest{};
};

struct FileEntry {
    std::string path;
    std::string action;  // "added", "replaced", "renamed", "edited"
    std::string backup;  // replaced, renamed (an occupant moved aside): relative to the backup folder
    std::string from;    // renamed
    std::string sha256;  // added, replaced: what we wrote (Repair compares against it)
    bool userData = false;
    // Optional content the setup downloaded (research/33 section 14: "voice/recognizer", "voice/llm-model", ...): "" for the
    // mod's own files. Verify() leaves these out (Repair can't put a download back; Transaction::VerifyContent checks them),
    // RemoveContent takes them out, Uninstall like any other file.
    std::string content;
    std::uint64_t size = 0;  // content files: their size, for the quick check (a full SHA-256 of 600 MB takes seconds)
    std::vector<ini::Edit> edits;  // edited
    std::vector<TocEdit> toc;      // toc
};

struct PackRecord {
    std::string id;
    std::string name;
    std::string method;       // "mem"
    std::string installedAt;  // ISO 8601, local time
};

// An add-on from the release's pinned downloads (install/Downloads) that this install uses: which release and file, by its
// SHA-256, so Repair, the update and a problem report can say exactly what is there.
struct AddOnRecord {
    std::string id;      // "dlss-runtime", "dlss-renderer", "squadmates"
    std::string tag;     // the GitHub release, e.g. "dlss-v0.5.3"
    std::string name;    // the file in it
    std::string sha256;  // the file's, as pinned
    bool operator==(AddOnRecord const&) const = default;
};

// The VR game settings the player chose when GamerSettings.ini didn't exist yet (the game makes it on its first start):
// kept here and applied once it does (Repair, the setup's "Start the game once", Settings > Apply). Mirrors
// settings::Choices.
struct PendingSettings {
    int width = 0;  // the stereo target; 0: keep the file's
    int height = 0;
    bool vsyncOff = true;
    bool motionBlurOff = true;
    bool filmGrainOff = true;
    bool hdrOff = true;
    bool eyeSizeAtFirstStart = false;  // settings::Choices' own
    bool operator==(PendingSettings const&) const = default;
};

struct Manifest {
    int schema = 1;
    std::string game = "LE1";
    std::string modVersion;
    std::string setupVersion;
    std::string installedAt;
    std::string loader;  // "mevr" (ours), "lebinkproxy", "other": which bink2w64.dll proxy loads the ASI
    std::vector<FileEntry> files;
    std::vector<std::string> dirs;  // folders we created (removed on uninstall when empty), in creation order
    std::vector<PackRecord> packs;
    bool gameSettings = false;  // the VR game settings are applied
    bool dlss = false;
    bool dlssChangePending = false;  // Repair can finish switching the host, menu and runtime together.
    bool neuralRendering = false;
    std::optional<PendingSettings> pendingSettings;  // chosen but not applied yet: the game hasn't made GamerSettings.ini
    // The resolution chosen was the setup's "auto": the host sets the headset's own eye size at the first VR start
    // (plugin/MainMenuSettings FirstStartEyeSize, once: [Display] eyeSizeSet in LE1MEVR.ini).
    bool eyeSizeAtFirstStart = false;
    std::vector<AddOnRecord> addOns;  // since 0.5.3; one per id

    // Records `a` in place of the add-on with its id; Forget takes one out.
    void RecordAddOn(AddOnRecord a);
    void ForgetAddOn(std::string_view id);
    FileEntry* Find(std::string_view path);
    FileEntry const* Find(std::string_view path) const;
    json::Value ToJson() const;
    static std::optional<Manifest> FromJson(json::Value const& value);
};

// Where things live for a game root, for one of its three games (Mass Effect 1 unless said: `Layout{root}`). Each game
// has its own manifest and backup folder in its own ASI folder.
struct Layout {
    std::filesystem::path root;  // ...\Mass Effect Legendary Edition
    GameId game = GameId::LE1;
    bool sharedContent = false;  // root is a shared content directory with its own record
    GameSpec const& Game() const { return Spec(game); }
    GamePaths const& Paths() const { return PathsFor(game); }
    std::filesystem::path Win64() const { return root / L"Game" / Spec(game).folderW / L"Binaries" / L"Win64"; }
    std::filesystem::path Asi() const { return Win64() / L"ASI"; }
    std::filesystem::path Config() const { return root / L"Game" / Spec(game).folderW / L"BioGame" / L"Config"; }
    std::filesystem::path ManifestFile() const { return (sharedContent ? root : Asi()) / L"MEVR-install.json"; }
    std::filesystem::path BackupDir() const { return (sharedContent ? root : Asi()) / L"MEVR-backup"; }
    // "Game/ME1/Binaries/Win64/ASI/LE1MEVR.asi" for a path under root.
    std::string Relative(std::filesystem::path const& full) const;
    std::filesystem::path Full(std::string_view relative) const;
};

// Relative paths of Mass Effect 1's install, and the launcher's, which the three games share. Another game's are
// Layout::Paths() (install/Game.hpp); for Mass Effect 1 those are these.
namespace paths {
inline constexpr char kWin64[] = "Game/ME1/Binaries/Win64";
inline constexpr char kAsi[] = "Game/ME1/Binaries/Win64/ASI";
inline constexpr char kBink[] = "Game/ME1/Binaries/Win64/bink2w64.dll";
inline constexpr char kBinkOriginal[] = "Game/ME1/Binaries/Win64/bink2w64_original.dll";
// Our loader in front of the launcher's own Bink too (research/33 section 12): it boots Mass Effect 1 for -game 1.
inline constexpr char kLauncherExe[] = "Game/Launcher/MassEffectLauncher.exe";
inline constexpr char kLauncherBink[] = "Game/Launcher/bink2w64.dll";
inline constexpr char kLauncherBinkOriginal[] = "Game/Launcher/bink2w64_original.dll";
inline constexpr char kLauncherLogs[] = "Game/Launcher/Logs";
inline constexpr char kLauncherLoaderLog[] = "Game/Launcher/Logs/MEVRLoader.log";
inline constexpr char kModAsi[] = "Game/ME1/Binaries/Win64/ASI/LE1MEVR.asi";
inline constexpr char kModIni[] = "Game/ME1/Binaries/Win64/ASI/LE1MEVR.ini";
inline constexpr char kHalcyonIni[] = "Game/ME1/Binaries/Win64/ASI/MELEVR.ini";
inline constexpr char kSetupExe[] = "Game/ME1/Binaries/Win64/ASI/MEVR-Setup.exe";
inline constexpr char kGamerSettings[] = "Game/ME1/BioGame/Config/GamerSettings.ini";
inline constexpr char kEngineIni[] = "Game/ME1/BioGame/Config/BIOEngine.ini";
inline constexpr char kSteamAppId[] = "Game/ME1/Binaries/Win64/steam_appid.txt";
inline constexpr char kExe[] = "Game/ME1/Binaries/Win64/MassEffect1.exe";
inline constexpr char kToc[] = "Game/ME1/BioGame/PCConsoleTOC.bin";
inline constexpr char kCockpitPackage[] = "Game/ME1/BioGame/CookedPCConsole/BIOG_MEVR_Cockpit.pcc";
inline constexpr char kCockpitScript[] = "Game/ME1/Binaries/Win64/ASI/cockpit/cockpit.txt";
// The cockpit package's name in the TOC (relative to the game's ME1 folder, as the TOC's own entries are).
inline constexpr char kCockpitTocName[] = "BioGame\\CookedPCConsole\\BIOG_MEVR_Cockpit.pcc";
} // namespace paths

// SHA-256 of a file as lower-case hex; "" if it can't be read.
std::string Sha256File(std::filesystem::path const& file);
std::string Sha256(std::string_view bytes);

std::optional<std::string> ReadFile(std::filesystem::path const& file);
// Through a temporary file and a rename, so a reader never sees half of it. False: GetLastError() says why.
bool WriteFileAtomic(std::filesystem::path const& file, std::string_view bytes);

// The file steps' retry while antivirus holds a file just written (Manifest.cpp's Retrying), for files outside a transaction
// (%LOCALAPPDATA%\MEVR\rig): true once the file is gone (or never was), or moved over `to`.
bool RemoveFileRetrying(std::filesystem::path const& file);
bool MoveFileRetrying(std::filesystem::path const& from, std::filesystem::path const& to);

// The current local time as "2026-10-23T14:05:00".
std::string NowIso();

// One install, uninstall or repair: every change goes through here and is recorded in the manifest (saved after each
// step, so an interrupted run can still be undone). Errors are collected, never thrown.
class Transaction {
public:
    explicit Transaction(Layout layout);

    // Loads the existing manifest (if any). False only if one exists and can't be parsed.
    bool Load();
    bool Save();
    Manifest& Data() { return manifest_; }
    Manifest const& Data() const { return manifest_; }
    bool Exists() const { return exists_; }
    Layout const& Where() const { return layout_; }

    // Copies `source` to `relative`. A file we didn't put there is backed up first (replaced); one we did is overwritten.
    bool CopyIn(std::filesystem::path const& source, std::string_view relative, bool userData = false, std::string_view content = {});
    // Writes `bytes` to `relative`, the same way.
    bool WriteIn(std::string_view relative, std::string_view bytes, bool userData = false, std::string_view content = {});
    // Moves the downloaded `source` (any drive; copied if it must be) to `relative`, recorded as `content`'s with the SHA-256
    // and size the caller already checked. An occupant we didn't put there is backed up first (replaced). Never reads it
    // into memory (the voice model is 600 MB).
    bool PlaceIn(std::filesystem::path const& source, std::string_view relative, std::string const& sha256, std::string_view content);
    // Takes out every file recorded as `content`'s (or whose content starts with `content` + "/": "voice" takes all of
    // voice/*): added ones deleted, replaced ones put back from the backup; then the folders we created that are empty now.
    // Forgotten as it goes; saved. False if one couldn't be removed (it stays on record).
    bool RemoveContent(std::string_view content);
    // `content`'s files (prefix as RemoveContent) that are missing or changed: by size (`deep` false), or by SHA-256.
    std::vector<std::string> VerifyContent(std::string_view content, bool deep) const;
    // Writes `bytes` only if `relative` doesn't exist (Halcyon's MELEVR.ini: never overwritten). True if it exists now.
    bool WriteIfMissing(std::string_view relative, std::string_view bytes, bool userData = false);
    // Renames `from` to `to` (both relative). An occupant of `to` is moved to the backup folder first.
    bool Rename(std::string_view from, std::string_view to);
    // Edits an ini file in place; the edits are recorded (unless we added the file ourselves). False if it's missing.
    bool EditIni(std::string_view relative, std::function<std::string(std::string_view, std::vector<ini::Edit>*)> const& edit);
    // Reverts the recorded edits of one ini file (Restore for the game settings) and forgets them.
    bool RevertIni(std::string_view relative);
    // Which values in the edited ini files the mod wrote after the install (settings::ModWrites: the game's resolution
    // from Halcyon's profiles, its depth of field): RevertIni and Uninstall put the player's values back over those too.
    // Set before either; read before Uninstall removes the mod's own files.
    void ModWrites(ini::Ours ours) { modWrites_ = std::move(ours); }
    // After another program wrote the ini file (Mass Effect Modder writes the game's graphics settings: research/33 section
    // 3): each key this install edited that held our value in `before` (the file's text before that program ran) and holds
    // another now gets ours back. A key the player had changed already stays theirs. The record keeps each key's first
    // `before`, so an uninstall still puts the player's own value back. False if the file can't be written.
    bool ReassertIni(std::string_view relative, std::string_view before);
    // Sets `name`'s entry in the TOC at `relative` to `size` (added if missing), recorded so uninstall takes it out again (or
    // puts back the size it had). Refuses a TOC whose entries aren't where our hash puts them.
    bool SetTocEntry(std::string_view relative, std::string_view name, std::uint32_t size, std::optional<toc::Digest> digest = {});
    // Takes our entry `name` out of the TOC at `relative` again (or puts back the size it had before us) and off the record.
    // Nothing when it isn't ours. False if the TOC can't be written.
    bool RemoveTocEntry(std::string_view relative, std::string_view name);

    // A file the mod writes at run time (LE1MEVR.ini, its logs), recorded as added user data so a full uninstall
    // deletes it and a "keep my settings" one keeps it. Only our own file names: whether or not it exists yet (one
    // that does is from an earlier install or deploy of ours). Nothing is written. No-op if already on record.
    bool RecordRuntimeFile(std::string_view relative);
    // A folder that is ours though we didn't create it in this run (the Logs folder the mod will create, or one an
    // earlier "keep my settings" uninstall left with only our files in it): removed on uninstall once empty. No-op if
    // already on record; saved with the next Save.
    void RecordDir(std::string_view relative);
    // Records what's already in place without touching it (an install record that was lost): `to` as renamed from
    // `from` (bink2w64_original.dll), or `relative` as a file we added (with its current hash).
    bool AdoptRenamed(std::string_view from, std::string_view to);
    bool AdoptAdded(std::string_view relative);
    // After a lost record: `name`'s entry already in the TOC at `relative` recorded as one we added (an uninstall removes it).
    // Nothing when it isn't there or is already on record.
    bool AdoptTocEntry(std::string_view relative, std::string_view name);
    // Forgets an entry (left alone on uninstall).
    void Forget(std::string_view relative);

    // Undoes everything recorded, newest first; then removes the backup folder, the folders we created (if empty) and
    // the manifest. `keepUserData`: files marked userData stay.
    bool Uninstall(bool keepUserData);

    // Files whose content isn't what we wrote (missing or changed), for Repair. Not the downloaded optional content's.
    std::vector<std::string> Verify() const;

    std::vector<std::string> const& Errors() const { return errors_; }
    std::vector<std::string> const& Log() const { return log_; }
    void Fail(std::string message);
    void Note(std::string message);
    // The errors after the first `from` become warnings in the log (a step that must never fail the whole: the rigged
    // bodies' build, install/Bodies).
    void DemoteErrors(std::size_t from);

private:
    bool EnsureParent(std::filesystem::path const& file);
    bool Backup(std::string_view relative, std::string& backupRelative);

    Layout layout_;
    Manifest manifest_;
    bool exists_ = false;
    std::vector<std::string> errors_;
    std::vector<std::string> log_;
    ini::Ours modWrites_;
};

} // namespace mevr::install
