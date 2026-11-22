// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>

struct ID3D11DeviceContext;
struct ID3D11Texture2D;

// The footage at half rate (research/85; the owner, 2026-11-22: "Is there anything we can do with the video footage to have the
// game play it back at half the frames as the game? I think it would be better for immersion"). While the 3D cinema screen is up
// and the mod says the game's camera films a remote place (conversation_world::Footage: a remote shot, game/ConversationWorld and
// game/SequelConversationWorld), with [Cinematics] remoteRate = half, the eye images the screen shows are held copies of the
// stereo pair, refreshed from every second new game frame (vr::cine_screen::FootageHold): the picture changes at half the game's
// rate while the headset's rate, the screen's place and the backdrop stay as they are. Every other frame on the screen
// (conversations, the rest of a cutscene) is the live pair, as before. Shared by the three renderers (MevrSeams::FootageSources).
namespace mevr::host::footage_hold {

// Present thread, once per present where a stereo pair goes into the eye images: `left` and `right` are the sources the
// renderer is about to copy into the eyes, `frameSerial` the renderer's count of new game frames (a new value: this present
// carries a new frame), `screenUp` whether the 3D screen shows this present. Replaces *left and *right with the held copies while
// the half rate applies (borrowed pointers, owned here: the caller releases what it got from its own source as before). A
// failure to make or copy the held textures leaves the live sources (full rate) and is logged once.
void Sources(ID3D11DeviceContext* context, ID3D11Texture2D** left, ID3D11Texture2D** right, std::uint64_t frameSerial,
             bool screenUp) noexcept;

// The snapshot's "cineScreen"."footage" block.
std::string StatusJson();

// At shutdown (the device's end): the held textures let go.
void Release() noexcept;

} // namespace mevr::host::footage_hold
