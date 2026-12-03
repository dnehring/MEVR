// SPDX-License-Identifier: MIT
#include "game/DirectorGrade.hpp"

#include "core/Log.hpp"
#include "core/WriteJournal.hpp"
#include "ue3/Handles.hpp"
#include "ue3/Types.hpp"

#include <cmath>

namespace mevr::game::director_grade {

namespace {
ue3::FieldRef gAlpha{"Engine.Camera", "CamOverridePostProcessAlpha", ue3::kEveryGame};
ue3::FieldRef gGrade{"Engine.Camera", "CamPostProcessSettings", ue3::kEveryGame};
ue3::FieldRef gDesaturation{gGrade, "Scene_Desaturation"};
ue3::FieldRef gHighLights{gGrade, "Scene_HighLights"};
ue3::FieldRef gShadows{gGrade, "Scene_Shadows"};

float gLogged = 0.0f;   // the weight last logged (a new one: a new shot's grade)
float gDesatLogged = -1.0f;
unsigned gWrites = 0;
bool gToldMissing = false;
} // namespace

void LeaveOut(ue3::Object* camera, char const* owner) {
    if (camera == nullptr) return;
    float* const alpha = gAlpha.In<float>(camera);
    if (alpha == nullptr) {
        if (!gToldMissing) {
            gToldMissing = true;
            log::Warn("{}: Engine.Camera.CamOverridePostProcessAlpha not found: the director's colour grade stays on the held view",
                owner);
        }
        return;
    }
    if (!std::isfinite(*alpha) || *alpha <= 0.0f) return;
    void const* const grade = gGrade.Address(camera);
    float const desat = grade != nullptr ? gDesaturation.Read<float>(grade).value_or(-1.0f) : -1.0f;
    if (*alpha != gLogged || desat != gDesatLogged) {
        ue3::Vector const high = grade != nullptr ? gHighLights.Read<ue3::Vector>(grade).value_or(ue3::Vector{}) : ue3::Vector{};
        ue3::Vector const shadows = grade != nullptr ? gShadows.Read<ue3::Vector>(grade).value_or(ue3::Vector{}) : ue3::Vector{};
        log::Info("{}: the director's colour grade (weight {:.2f}: desaturation {:.2f}, highlights ({:.2f}, {:.2f}, {:.2f}), shadows "
                  "({:.2f}, {:.2f}, {:.2f})) left out of the held view; the room keeps its own ({} writes so far)",
            owner, *alpha, desat, high.x, high.y, high.z, shadows.x, shadows.y, shadows.z, gWrites);
        gLogged = *alpha;
        gDesatLogged = desat;
    }
    *alpha = 0.0f;
    write_journal::Wrote("DirectorGrade.camOverridePostProcessAlpha", alpha, sizeof(float));
    ++gWrites;
}

unsigned Writes() {
    return gWrites;
}

} // namespace mevr::game::director_grade
