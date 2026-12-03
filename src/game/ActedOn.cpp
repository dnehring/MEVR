// SPDX-License-Identifier: MIT
#include "game/ActedOn.hpp"

#include "core/vr/ConversationWorld.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Runtime.hpp"

namespace mevr::game::acted_on {

namespace cw = vr::conversation_world;

namespace {
ue3::ClassRef gInterpClass{"Engine.SeqAct_Interp", ue3::kEveryGame};
ue3::FieldRef gIsPlaying{"Engine.SeqAct_Interp", "bIsPlaying", ue3::kEveryGame};
bool gOn = true;
} // namespace

std::string PlayingMatinee(int game) {
    ue3::Class* const cls = gInterpClass.Get();
    if (cls == nullptr || !gOn || !ue3::runtime::Up()) return {};
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsA(o, cls) || !gIsPlaying.ReadBool(o).value_or(false) || !r.IsAlive(o)) continue;
        std::string path = r.FullName(o);
        if (cw::MatineeActsOnPlayer(path, game)) return path;
    }
    return {};
}

std::string PlayingRomanceMatinee(int game) {
    ue3::Class* const cls = gInterpClass.Get();
    if (cls == nullptr || !ue3::runtime::Up()) return {};
    ue3::Reflection& r = ue3::runtime::Get();
    for (std::int32_t i = 0, n = r.ObjectCount(); i < n; ++i) {
        ue3::Object* const o = r.ObjectAt(i);
        if (o == nullptr || !r.IsA(o, cls) || !gIsPlaying.ReadBool(o).value_or(false) || !r.IsAlive(o)) continue;
        std::string path = r.FullName(o);
        if (cw::IsRomanceMatinee(path, game)) return path;
    }
    return {};
}

bool On() {
    return gOn;
}

void SetOn(bool on) {
    gOn = on;
}

} // namespace mevr::game::acted_on
