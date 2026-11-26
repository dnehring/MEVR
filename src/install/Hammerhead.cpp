// SPDX-License-Identifier: MIT
#include "install/Installer.hpp"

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
        tx.Fail("Damaged Hammerhead payload: " + path.filename().string() + ". Download the release again.");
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
    constexpr char fitted[] = "05fd618aa716a5c3e5f4ca33aab92cbc1cdf1cbb98f7159887e1cf68811ef10f";
    constexpr char patchHash[] = "ca70098807fa76fd0f564efc35d170779eed67db35d36e42c5f6586bf92ccb39";
    constexpr char clipPath[] = "Game/ME2/Binaries/Win64/ASI/HammerheadTerminal.mevrclip.json";
    constexpr char clipHash[] = "5832bc0a9bb74590826704a11acfe7d671ad5dd11104a9ece0657f5930931ed0";
    constexpr char clipPatchHash[] = "75b030022e0347467376fafa66a27ec32137f281da9898d7c298c04f6ced2c85";
    constexpr std::uint32_t size = 21834014;
    constexpr toc::Digest digest{0xcb,0x35,0x29,0x0f,0xd1,0x71,0xb0,0x80,0x6c,0xc8,0xf3,0xdf,0xde,0xb6,0x2b,0x29,0x57,0x0f,0xc9,0xd9};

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
    std::optional<std::string> cockpit;
    if (current != fitted) {
        if (!original && owned && !owned->backup.empty())
            original = ReadFile(layout.BackupDir() / detect::Wide(owned->backup));
        if (!original || (current.empty() ? Sha256(*original) : current) != stock) {
            tx.Fail("Firewalker BioD_N7DriveBy.pcc differs from the supported stock mission. The cockpit cannot be applied to this copy.");
            return false;
        }
        cockpit.emplace(size, '\0');
        if (!Expand(tx, patchPath, *original, patchHash, fitted, *cockpit)) return false;
    }

    // Validate both outputs before changing the mission. A pre-existing manual
    // install is left in place; only files actually written are owned by Setup.
    if (Sha256File(layout.Full(clipPath)) != clipHash) {
        std::string terminal(1168239, '\0');
        if (!Expand(tx, patchPath.parent_path() / L"Terminal.delta", cockpit ? *cockpit : *original,
                    clipPatchHash, clipHash, terminal) || !tx.WriteIn(clipPath, terminal)) return false;
    }
    if (cockpit && !tx.WriteIn(mission, *cockpit)) return false;
    if ((record->size != size || record->sha1 != digest) && !tx.SetTocEntry(table, entry, size, digest)) {
        if (cockpit) tx.WriteIn(mission, *original);
        return false;
    }
    tx.Note("Installed the Firewalker Hammerhead cockpit");
    return true;
}

} // namespace mevr::install
