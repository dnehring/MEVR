// SPDX-License-Identifier: MIT
#include "install/Installer.hpp"

#include "core/Ini.hpp"

#include <Windows.h>
#include <msdelta.h>

namespace mevr::install {

namespace {
bool Expand(Transaction& tx, std::filesystem::path const& path, std::string const& source,
            std::string_view patchHash, std::string_view expected, std::string& result) {
    auto patch = ReadFile(path);
    auto input = [](std::string const& s) -> DELTA_INPUT { return {{s.data()}, s.size(), FALSE}; };
    if (!patch || Sha256(*patch) != patchHash ||
        !ApplyDeltaProvidedB(DELTA_FLAG_NONE, input(source), input(*patch), result.data(), result.size()) ||
        Sha256(result) != expected) {
        tx.Fail("Damaged Hammerhead payload: " + mevr::ini::Utf8(path.filename()) + ". Download the release again.");
        return false;
    }
    return true;
}
} // namespace

// v055 is a change to a placed vehicle in this mission. Other Firewalker maps
// keep their stock pawn and camera. All paths are relative to the selected installation.
bool InstallHammerhead(Transaction& tx, Payload const& payload) {
    constexpr char mission[] = "Game/ME2/BioGame/DLC/DLC_UNC_Hammer01/CookedPCConsole/BioD_N7DriveBy.pcc";
    constexpr char table[] = "Game/ME2/BioGame/DLC/DLC_UNC_Hammer01/PCConsoleTOC.bin";
    constexpr char entry[] = "CookedPCConsole\\BioD_N7DriveBy.pcc";
    constexpr char stock[] = "9ae65ee2921c8be34441e7c816a96c44cc3158a52c5ddcf1e11dcd879290de32";
    // v055, the cockpit Firewalker.delta makes from the stock mission (and Terminal.delta's base)...
    constexpr char cockpitHash[] = "05fd618aa716a5c3e5f4ca33aab92cbc1cdf1cbb98f7159887e1cf68811ef10f";
    constexpr std::uint32_t cockpitSize = 21834014;
    constexpr char patchHash[] = "ca70098807fa76fd0f564efc35d170779eed67db35d36e42c5f6586bf92ccb39";
    // ...and v056, what Scope.delta makes of v055: the gun-camera scope rows (tools/hammerhead/scope, game/HammerheadScope).
    constexpr char fitted[] = "10225b39d9d06e495e87546c5ef183128594266d76b8342855019fd356e4ffca";
    constexpr char scopeHash[] = "78dc410a063d659b76b1ea980d6a59132ca52270a291edb514439e09a8fe47c6";
    constexpr char clipPath[] = "Game/ME2/Binaries/Win64/ASI/HammerheadTerminal.mevrclip.json";
    constexpr char clipHash[] = "5832bc0a9bb74590826704a11acfe7d671ad5dd11104a9ece0657f5930931ed0";
    constexpr char clipPatchHash[] = "75b030022e0347467376fafa66a27ec32137f281da9898d7c298c04f6ced2c85";
    constexpr std::uint32_t size = 22463425;
    constexpr toc::Digest digest{0x16,0x15,0x12,0x49,0xbb,0xad,0x1d,0x37,0xc0,0x7e,0xbf,0x6a,0x07,0xdb,0x70,0xf8,0x02,0x9c,0xdf,0x69};

    auto const& layout = tx.Where();
    auto const patchPath = payload.dir / L"hammerhead/Firewalker.delta";
    std::error_code ec;
    if (layout.game != GameId::LE2 || !std::filesystem::exists(patchPath.parent_path(), ec)) return true;
    auto const* owned = tx.Data().Find(mission);
    if (!owned && !std::filesystem::exists(layout.Full(table).parent_path(), ec)) {
        tx.Note("Firewalker DLC is absent; skipped the Hammerhead cockpit");
        return true;
    }
    auto const tocBytes = ReadFile(layout.Full(table));
    auto const tocFile = tocBytes ? toc::Parse(*tocBytes) : std::nullopt;
    auto const* record = tocFile ? toc::FindEntry(*tocFile, entry) : nullptr;
    if (!record || !toc::Consistent(*tocFile)) {
        tx.Fail("The Firewalker DLC table has no usable mission entry. Verify the DLC and retry.");
        return false;
    }
    auto original = ReadFile(layout.Full(mission));
    auto const current = original ? Sha256(*original) : std::string();
    std::optional<std::string> cockpit;  // v055: the stock mission's cockpit, the base of the terminal clip and of the scope
    std::optional<std::string> scoped;   // v056: what is written
    if (current == cockpitHash) {
        cockpit = original;  // an earlier Setup's cockpit: only the scope is new
    } else if (current != fitted) {
        if (!original && owned && !owned->backup.empty())
            original = ReadFile(layout.BackupDir() / detect::Wide(owned->backup));
        if (!original || (current.empty() ? Sha256(*original) : current) != stock) {
            tx.Fail("Firewalker BioD_N7DriveBy.pcc differs from the supported stock mission. The cockpit cannot be applied to this copy.");
            return false;
        }
        cockpit.emplace(cockpitSize, '\0');
        if (!Expand(tx, patchPath, *original, patchHash, cockpitHash, *cockpit)) return false;
    }
    if (cockpit) {
        scoped.emplace(size, '\0');
        if (!Expand(tx, patchPath.parent_path() / L"Scope.delta", *cockpit, scopeHash, fitted, *scoped)) return false;
    }

    // Validate both outputs before changing the mission. A pre-existing manual
    // install is left in place; only files actually written are owned by Setup.
    if (Sha256File(layout.Full(clipPath)) != clipHash) {
        if (!cockpit) {
            tx.Note("The Hammerhead terminal pose is missing and its base cockpit is no longer on disk; skipped it");
        } else {
            std::string terminal(1168239, '\0');
            if (!Expand(tx, patchPath.parent_path() / L"Terminal.delta", *cockpit,
                        clipPatchHash, clipHash, terminal) || !tx.WriteIn(clipPath, terminal)) return false;
        }
    }
    if (scoped && !tx.WriteIn(mission, *scoped)) return false;
    if ((record->size != size || record->sha1 != digest) && !tx.SetTocEntry(table, entry, size, digest)) {
        if (scoped) tx.WriteIn(mission, *original);
        return false;
    }
    tx.Note("Installed the Firewalker Hammerhead cockpit");
    return true;
}

} // namespace mevr::install
