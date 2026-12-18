// SPDX-License-Identifier: MIT
// The hybrid stereo's controller for the sequels' renderers (plugin/AlternateEyeController.hpp says what it is). Moved
// unchanged in what it does from ME2's renderer (src/halcyon/le2/me2_xr.cpp, class AfwExperiment, written by MEVR in
// e0c3db6d and cb593b80); the renderer's globals it read (the context, the session, the eye images' size, its log) now
// come in through Renderer.

#include "plugin/AlternateEyeController.hpp"

#include "core/d3d11/AlternateEyeWarp.hpp"
#include "core/d3d11/DeviceResourceTracker.hpp"
#include "plugin/AlternateEyeExperiment.hpp"
#include "plugin/DepthCapture.hpp"
#include "plugin/DepthLayer.hpp"

#include <Windows.h>
#include <d3d11.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace mevr::host::alternate_eye {
namespace {

namespace afw = mevr::d3d11::alternate_eye;
namespace afw_depth = mevr::host::depth_layer;

class Controller {
public:
    Frame Render(Renderer const& host, int mode, bool eligible, bool freshPair, int pass0Eye, std::uint64_t sequence,
                 ID3D11Texture2D* pass0, ID3D11Texture2D* backbuffer, std::uint64_t world) {
        if (!mode) return {};
        host_ = host;
        world_ = world;   // research/78 "AFW with DLSS": the raster record's world
        if (!eligible) { Reset(); return {}; }
        bool const dbg = afw_depth::CurrentSettings().alternateFrameWarpDebug;
        warp_.SetDebugView(dbg);   // research/78 "A moving head"
        inEngineDebugView.store(dbg, std::memory_order_relaxed);
        if (mode != lastMode_) {
            Reset();
            lastMode_ = mode;
        }

        D3D11_TEXTURE2D_DESC colour{};
        backbuffer->GetDesc(&colour);
        if (!measuredSource_) {
            measuredSource_ = true;
            Log("[AFW-HEADSET] mode=" + std::to_string(mode) + " render=" + std::to_string(colour.Width) + "x" +
                std::to_string(colour.Height) + " submit=" + std::to_string(host_.submitWidth) + "x" +
                std::to_string(host_.submitHeight));
        }
        afw_depth::capture::EyeDepth inputs[2];
        bool const single = afw_depth::capture::PeekAlternateEye(true, sequence, colour, inputs);
        char const* captureFailure = freshPair ? (single ? "one-depth-render" : "depth-pair") : "no-fresh-colour";
        bool const pair = !single && freshPair &&
            afw_depth::capture::PeekAlternateEye(false, sequence, colour, inputs, &captureFailure);
        const auto now = GetTickCount64();
        ++frames_;
        Frame result;

        if (pair) {
            afw::Camera first, second;
            const bool cameras = ReadCamera(inputs[0], first) && ReadCamera(inputs[1], second);
            bool const inEngineDone = mode == 5 && inEngineWarpedThisFrame.exchange(false, std::memory_order_acq_rel);
            if (mode == 5 && cameras && inEngineDone) {
                int eye = inEngineActualEye.load(std::memory_order_relaxed);
                if (eye != 0 && eye != 1) eye = afw::EyeOf(first, second);
                if (eye == 0 || eye == 1) {
                    if (eye == lastEye_) ReportFailure("same-eye-twice", sequence);
                    reference_[eye] = first;
                    reference_[1 - eye] = second;
                    lastReal_[eye] = first;
                    haveReal_[eye] = true;
                    lastPairMs_ = now;
                    nextEye_ = 1 - eye;
                    lastEye_ = eye;
                    historyPairs_ += inEngineHistoryUsed.load(std::memory_order_relaxed) ? 1u : 0u;
                    result = {backbuffer, pass0, eye, false, true, true};
                    mevr::host::testloop::OnAfwForegroundSource(backbuffer);
                    Grant(mode);
                } else {
                    result.foreground = true;
                    ReportFailure("same-eye-origin", sequence, &first, &second);
                    ++rejected_;
                    Reset();
                }
            } else if (mode == 5 && cameras && IsForegroundProjection(second.a, second.b)) {
                // research/78 "A moving head": this frame's own two cameras, no stored pair to match.
                result = MovingHybrid(first, second, inputs, pass0, backbuffer, sequence, now);
                result.foreground = true;
                if (result.warped) Grant(mode);
                else { ++rejected_; Reset(); }
            } else if (mode >= 3 && cameras && IsForegroundProjection(second.a, second.b)) {
                result.foreground = true;
                int const eye = ready_ ? ReferenceEye(first) : -1;
                if (!ready_) {
                    ReportFailure("no-reference", sequence);
                } else if (eye < 0) {
                    auto const& expected = reference_[nextEye_];
                    if (first.a != expected.a || first.b != expected.b) {
                        ReportFailure("full-eye-depth-projection", sequence, &first, &expected);
                    } else {
                        ReportRasterFailure("full-eye", sequence, first, expected);
                    }
                } else if (!SameRaster(second, reference_[1 - eye])) {
                    ReportRasterFailure("near-eye", sequence, second, reference_[1 - eye]);
                } else {
                    // the near render's own depth terms: its layer through 90% of the range, as mode 5's
                    const afw::NearLayer nearLayer{backbuffer, DepthOf(inputs[1]), kForegroundFar, second.a, second.b};
                    char const* warpFailure = nullptr;
                    result = Warp(eye, false, pass0, inputs[0], eye != lastEye_, &nearLayer, false, &warpFailure);
                    if (result.warped) mevr::host::testloop::OnAfwForegroundSource(backbuffer);
                    else ReportFailure(warpFailure ? warpFailure : "warp-output", sequence);
                }
                if (result.warped) Grant(mode);
                else { ++rejected_; Reset(); }
            } else if (cameras && first.view.preViewTranslation != second.view.preViewTranslation) {
                if (foregroundPending_) ReportFailure("expected-near-projection", sequence, &second);
                afw::Camera camera[2];
                camera[pass0Eye] = first;
                camera[1 - pass0Eye] = second;
                bool const steady = ready_ && SameCamera(reference_[0], camera[0]) && SameCamera(reference_[1], camera[1]);
                // Mode 2 has both current eye matrices. Modes that skip or clip a render still require steady cameras.
                const bool continuity = mode == 2 && ready_ && lastPair_ && sequence == lastPair_ + 1 &&
                    now - lastPairMs_ <= 100 && colour.Width == lastPairWidth_ && colour.Height == lastPairHeight_ &&
                    CompatibleHistory(reference_[0], camera[0]) && CompatibleHistory(reference_[1], camera[1]);
                // mode 5 keeps the last real eyes across a rendered pair: MovingHybrid checks their age and pose itself.
                const bool keepHistory = mode == 5 || (mode == 2 ? continuity : steady && mode != 1);
                if (!keepHistory) warp_.ResetHistory();
                reference_[0] = camera[0];
                reference_[1] = camera[1];
                stereoRef_[0] = camera[0];   // mode 5's camera log: the last rendered pair, untouched by the hybrid
                stereoRef_[1] = camera[1];
                stereoRefMs_ = now;
                ready_ = true;
                if (mode == 2) {
                    const int eye = nextEye_;
                    auto* actual = eye == pass0Eye ? pass0 : backbuffer;
                    result = Warp(eye, false, actual, inputs[eye == pass0Eye ? 0 : 1], continuity, nullptr, true);
                    if (result.warped) {
                        lastPair_ = sequence;
                        lastPairMs_ = now;
                        lastPairWidth_ = colour.Width;
                        lastPairHeight_ = colour.Height;
                        historyPairs_ += continuity ? 1u : 0u;
                        historyMovingPairs_ += continuity && !steady ? 1u : 0u;
                        mevr::host::testloop::OnAfwReferenceSource(eye == pass0Eye ? backbuffer : pass0);
                    } else {
                        Reset();
                    }
                } else if ((steady || mode == 5) && warp_.Ready(host_.context, WarpSize(colour))) {
                    Grant(mode);   // mode 5 asks for the hybrid pair after any readable pair, moving or not
                }
            } else {
                result.foreground = foregroundPending_;
                if (foregroundPending_) ReportFailure(cameras ? "same-eye-origin" : "unreadable-camera", sequence);
                Reset();
            }
        } else if (single && mode == 1 && ready_) {
            afw::Camera actual;
            if (ReadCamera(inputs[0], actual)) {
                const int eye = ReferenceEye(actual);
                if (eye >= 0) result = Warp(eye, true, backbuffer, inputs[0], eye != lastEye_);
            }
            if (result.warped) Grant(mode);
            else { ++rejected_; Reset(); }
        } else {
            ++missing_;
            result.foreground = foregroundPending_;
            if (foregroundPending_) ReportFailure(captureFailure, sequence);
            Reset();
        }

        if (result.warped) {
            ++warped_;
            single_ += result.single ? 1u : 0u;
            foreground_ += result.foreground ? 1u : 0u;
            if (!announced_) {
                announced_ = true;
                Log("[AFW] first reconstructed pair, real eye " + std::to_string(result.actualEye) +
                    ", engine renders " + std::to_string(result.single ? 1 : 2) + ", source " +
                    std::to_string(colour.Width) + "x" + std::to_string(colour.Height) +
                    (result.foreground ? ", opposite eye has a native near pass" : ""));
            }
        }
        if (!window_) window_ = now;
        if (now - window_ >= 2000) {
            const auto culled = distantInstancesCulled.load(std::memory_order_relaxed);
            const auto ieWarps = inEngineWarps.load(std::memory_order_relaxed);
            const auto ieAdmit = inEngineAdmittedInstances.load(std::memory_order_relaxed);
            const auto ieFails = inEngineFallbacks.load(std::memory_order_relaxed);
            Log("[AFW] mode=" + std::to_string(mode) + " eligible=" + std::to_string(frames_) +
                " warped=" + std::to_string(warped_) + " single=" + std::to_string(single_) +
                " foreground=" + std::to_string(foreground_) + " historyPairs=" + std::to_string(historyPairs_) +
                " movingHistoryPairs=" + std::to_string(historyMovingPairs_) + " rejected=" + std::to_string(rejected_) +
                " missing=" + std::to_string(missing_) + " culledInstances=" + std::to_string(culled - lastCullCount_) +
                " blackNearRenders=" + std::to_string(nearColourClears.load(std::memory_order_relaxed) - lastClears_) +
                " inEngineWarps=" + std::to_string(ieWarps - lastInEngineWarps_) +
                " admittedTrans=" + std::to_string(ieAdmit - lastInEngineAdmitted_) +
                " inEngineFails=" + std::to_string(ieFails - lastInEngineFails_));
            lastClears_ = nearColourClears.load(std::memory_order_relaxed);
            lastInEngineWarps_ = ieWarps;
            lastInEngineAdmitted_ = ieAdmit;
            lastInEngineFails_ = ieFails;
            if (!failures_.empty()) {
                std::string counts;
                for (auto const& [check, count] : failures_) {
                    counts += " " + std::string(check.second) + "@eye" + std::to_string(check.first) +
                        "=" + std::to_string(count);
                }
                Log("[AFW-CHECKS]" + counts);
                failures_.clear();
            }
            lastCullCount_ = culled;
            window_ = now;
            frames_ = warped_ = single_ = foreground_ = rejected_ = missing_ = historyPairs_ = historyMovingPairs_ = 0;
        }
        return result;
    }

    void RecordHeadset(Renderer const& host, Output output, float const (&p)[3], float const (&q)[4]) {
        host_ = host;
        const auto now = GetTickCount64();
        if (lastHeadMs_ && now - lastHeadMs_ < 250) {
            auto const& lastP = lastPosition_;
            auto const& lastQ = lastOrientation_;
            const float dot = q[0] * lastQ[0] + q[1] * lastQ[1] + q[2] * lastQ[2] + q[3] * lastQ[3];
            const float sameSign = dot < 0 ? -1.0f : 1.0f;
            auto square = [](float v) { return v * v; };
            // 0.4 mm or 0.1 degrees between measured submits. Quaternion distance uses the shortest arc.
            const bool moving = square(p[0] - lastP[0]) + square(p[1] - lastP[1]) + square(p[2] - lastP[2]) >= 0.00000016f ||
                square(q[0] - sameSign * lastQ[0]) + square(q[1] - sameSign * lastQ[1]) +
                square(q[2] - sameSign * lastQ[2]) + square(q[3] - sameSign * lastQ[3]) >= 0.000000762f;
            ++headsetCounts_[moving][static_cast<unsigned>(output)];
        }
        for (int i = 0; i < 3; ++i) lastPosition_[i] = p[i];
        for (int i = 0; i < 4; ++i) lastOrientation_[i] = q[i];
        lastHeadMs_ = now;
        if (headsetWindowMs_ == 0) headsetWindowMs_ = now;
        if (now - headsetWindowMs_ >= 1000) {
            Log("[AFW-HEADSET] stillHybrid=" + std::to_string(headsetCounts_[0][0]) +
                " stillStereo=" + std::to_string(headsetCounts_[0][1]) + " stillOther=" + std::to_string(headsetCounts_[0][2]) +
                " movingHybrid=" + std::to_string(headsetCounts_[1][0]) + " movingStereo=" + std::to_string(headsetCounts_[1][1]) +
                " movingOther=" + std::to_string(headsetCounts_[1][2]));
            for (auto& counts : headsetCounts_) counts.fill(0);
            headsetWindowMs_ = now;
        }
    }

    void Reset() {
        nextDrawEye.store(-1, std::memory_order_release);
        cullDistantInstances.store(false, std::memory_order_release);
        clearNearColour.store(false, std::memory_order_release);   // research/78 "Effects that write no depth"
        inEngineWarp.store(false, std::memory_order_release);
        inEngineWarpedThisFrame.store(false, std::memory_order_release);
        ready_ = false;
        foregroundPending_ = false;
        lastEye_ = -1;
        lastPair_ = 0;
        haveReal_[0] = haveReal_[1] = false;
        warp_.ResetHistory();
    }

    void ShutdownGpu() {
        Reset();
        warp_.Shutdown();
    }

private:
    void Log(std::string const& line) const {
        if (host_.log != nullptr) host_.log(line);
    }

    // research/78 "A moving head" (mode 5): the hybrid pair warped from the full eye's camera to the clipped pass's camera
    // with the full depth terms, both from this frame. Mode 4 warps between the cameras of the last rendered pair and so
    // needs the head still to within 0.25 mm and about 0.01 degrees, which a tracked headset never is. The full eye is found
    // by where its camera sits, not by which eye was asked for. History (the destination eye's last real image, for what the
    // source eye can't see) is reprojected from its own camera when it is the previous frame's and within 10 degrees and
    // 25 cm (CompatibleHistory).
    Frame MovingHybrid(afw::Camera first, afw::Camera second, afw_depth::capture::EyeDepth const (&inputs)[2],
                       ID3D11Texture2D* pass0, ID3D11Texture2D* backbuffer, std::uint64_t sequence, std::uint64_t now) {
        if (!ready_) {
            ReportFailure("no-reference", sequence);
            return {};
        }
        if (first.a != reference_[0].a || first.b != reference_[0].b) {
            ReportFailure("full-eye-depth-projection", sequence, &first, &reference_[0]);
            return {};
        }
        int const eye = afw::EyeOf(first, second);
        if (eye < 0) {
            ReportFailure("same-eye-origin", sequence, &first, &second);
            return {};
        }
        // Counted, not refused: the game thread alternates by itself (kAlternate), one frame ahead of this thread, so the
        // eye asked for here is not this frame's; an eye drawn twice running leaves the other eye without history.
        if (eye == lastEye_) ReportFailure("same-eye-twice", sequence);
        // research/78 "AFW with DLSS": with DLSS SR the renders are jittered and DLSS's output is not, so the warp's cameras
        // are taken without the jitter (exactly: afw::Unjittered), and the render-sized images are read at the unjittered
        // place (the grid's shift).
        afw_depth::capture::EyeDepth guided[2] = {inputs[0], inputs[1]};
        afw::RenderGrid grid{};
#if defined(MEVR_STEREO_NGX)
        bool const sr = afw_depth::AlternateEyeSrWanted();
#else
        bool const sr = false;
#endif
        if (sr) {
            D3D11_TEXTURE2D_DESC rendered{};
            pass0->GetDesc(&rendered);
            if (!afw_depth::capture::AlternateEyeGuides(world_, rendered, guided) || !guided[0].jitterNdc) {
                ReportFailure("sr-raster-record", sequence);
                return {nullptr, pass0, eye, false, true};   // as a failed warp: the full eye in both (Render's caller)
            }
            auto const& j = *guided[0].jitterNdc;
            first = afw::Unjittered(first, j[0], j[1]);
            second = afw::Unjittered(second, j[0], j[1]);
            grid = {rendered.Width, rendered.Height, j[0] * rendered.Width * 0.5f, -j[1] * rendered.Height * 0.5f};
        }
        afw::Camera const destination = afw::WithDepthTerms(second, first.a, first.b);
        if (now - cameraLogMs_ >= 2000) {   // the cameras behind the warp, beside the last rendered pair's
            cameraLogMs_ = now;
            auto const text = [](char const* name, afw::Camera const& c) {
                char buffer[640];
                auto const& m = c.view.tvp;
                auto const& o = c.view.preViewTranslation;
                std::snprintf(buffer, sizeof(buffer),
                    " %s{pvt=%.9g,%.9g,%.9g a=%.7g b=%.7g tvp=%.6g,%.6g,%.6g,%.6g|%.6g,%.6g,%.6g,%.6g|%.6g,%.6g,%.6g,%.6g|"
                    "%.6g,%.6g,%.6g,%.6g}", name, o[0], o[1], o[2], c.a, c.b, m[0], m[1], m[2], m[3], m[4], m[5], m[6], m[7],
                    m[8], m[9], m[10], m[11], m[12], m[13], m[14], m[15]);
                return std::string(buffer);
            };
            Log("[AFW-CAMERAS] eye=" + std::to_string(eye) + " pairAgeMs=" + std::to_string(now - stereoRefMs_) +
                text("full", first) + text("near", second) + text("destination", destination) +
                text("pairSame", stereoRef_[eye]) + text("pairOther", stereoRef_[1 - eye]) +
                " historyAgeMs=" + std::to_string(now - lastPairMs_) + text("history", lastReal_[1 - eye]));
        }
        bool const history = lastEye_ == 1 - eye && haveReal_[1 - eye] && now - lastPairMs_ <= 100 &&
            CompatibleHistory(lastReal_[1 - eye], destination);
        reference_[eye] = first;
        reference_[1 - eye] = destination;
        // the near render's own depth terms: its layer is used through 90% of the range (research/78 "A moving head"), and
        // its effects when it began on black (research/78 "Effects that write no depth")
        const afw::NearLayer nearLayer{backbuffer, DepthOf(inputs[1]), kForegroundFar, second.a, second.b,
                                       nearColourCleared.load(std::memory_order_relaxed)};
        char const* failure = nullptr;
        ID3D11Texture2D* source = pass0;
#if defined(MEVR_STEREO_NGX)
        // research/78 "AFW with DLSS": the whole eye reconstructed by DLSS SR with its own history (two frames back), then
        // warped at DLSS's size; depth and the near layer stay at the render's size.
        if (sr) {
            char const* srFailure = "sr-evaluate";
            source = afw_depth::AlternateEyeSr(host_.context, host_.session, world_, sequence, eye, pass0, guided[0],
                                               host_.submitWidth, host_.submitHeight, &srFailure);
            if (!source) {
                ReportFailure(srFailure, sequence);
                return {nullptr, pass0, eye, false, true};   // as a failed warp: the full eye in both (Render's caller)
            }
        }
#endif
        Frame result = Warp(eye, false, source, inputs[0], history, &nearLayer, true, &failure, grid.width ? &grid : nullptr);
        if (!result.warped) {
            ReportFailure(failure ? failure : "warp-output", sequence);
            return result;
        }
        lastReal_[eye] = first;
        haveReal_[eye] = true;
        lastPairMs_ = now;
        historyPairs_ += history ? 1u : 0u;
        mevr::host::testloop::OnAfwForegroundSource(backbuffer);
        return result;
    }

    void Grant(int mode) {
        foregroundPending_ = mode >= 3;
        cullDistantInstances.store(mode >= 4, std::memory_order_release);
        bool const useInEngine = mode == 5 && afw_depth::CurrentSettings().alternateFrameWarpInEngine &&
                                 inEngineHooksReady.load(std::memory_order_acquire);
        inEngineWarp.store(useInEngine, std::memory_order_release);
        // research/78 "Effects that write no depth": legacy black near render only when in-engine HDR warp is off
        clearNearColour.store(!useInEngine && mode == 5 && afw_depth::CurrentSettings().alternateFrameWarpEffects,
                              std::memory_order_release);
        nextDrawEye.store(nextEye_ + (foregroundPending_ ? kForegroundPair : 0) +
                              (mode == 5 ? kAlternate : 0),  // research/78 "A moving head"
                          std::memory_order_release);
    }

    // research/78 "AFW with DLSS": the hybrid warps DLSS's output, so the rendered pairs between its frames keep the warp at
    // that size (a change of size drops its history).
    static D3D11_TEXTURE2D_DESC WarpSize(D3D11_TEXTURE2D_DESC desc) {
#if defined(MEVR_STEREO_NGX)
        unsigned width = 0, height = 0;
        if (afw_depth::AlternateEyeSrTarget(&width, &height)) {
            desc.Width = width;
            desc.Height = height;
        }
#endif
        return desc;
    }

    int ReferenceEye(afw::Camera const& camera) const {
        return SameCamera(camera, reference_[0]) ? 0 : SameCamera(camera, reference_[1]) ? 1 : -1;
    }

    static bool ReadCamera(afw_depth::capture::EyeDepth const& depth, afw::Camera& camera) {
        auto const& p = depth.projection;
        if (!depth.renderView || !(std::abs(p.p15) <= 0.00001f && std::abs(p.p11) >= 0.001f) ||
            !std::isfinite(p.p11) ||
            !std::isfinite(p.p10) || !std::isfinite(p.p14) || std::abs(p.p14) < 0.001f) return false;
        camera = {*depth.renderView, p.p10 / p.p11, p.p14};
        return true;
    }

    static bool SameCamera(afw::Camera const& a, afw::Camera const& b) {
        if (a.a != b.a || a.b != b.b) return false;
        return SameRaster(a, b);
    }

    static bool CompatibleHistory(afw::Camera const& previous, afw::Camera const& current) {
        return afw::CompatibleHistory(previous, current);
    }

    // Component indices 0..15 describe the translated view-projection matrix.
    // Indices 16..18 describe the pre-view translation in Unreal units.
    static int RasterMismatch(afw::Camera const& a, afw::Camera const& b) {
        for (std::size_t i = 0; i < a.view.tvp.size(); ++i)
            if (i % 4 != 2 && !(std::abs(a.view.tvp[i] - b.view.tvp[i]) <= 0.0002f)) return static_cast<int>(i);
        for (std::size_t i = 0; i < a.view.preViewTranslation.size(); ++i)
            if (!(std::abs(a.view.preViewTranslation[i] - b.view.preViewTranslation[i]) <= 0.025f))
                return 16 + static_cast<int>(i);
        return -1;
    }

    static bool SameRaster(afw::Camera const& a, afw::Camera const& b) {
        return RasterMismatch(a, b) < 0;
    }

    void ReportRasterFailure(std::string_view eye, std::uint64_t sequence,
                             afw::Camera const& camera, afw::Camera const& expected) {
        const int component = RasterMismatch(camera, expected);
        if (component < 0) return;
        const bool matrix = component < 16;
        ReportFailure(eye == "full-eye" ? (matrix ? "full-eye-matrix" : "full-eye-origin")
                                       : (matrix ? "near-eye-matrix" : "near-eye-origin"),
                      sequence, nullptr, nullptr, matrix ? component : component - 16,
                      matrix ? camera.view.tvp[component] - expected.view.tvp[component]
                             : camera.view.preViewTranslation[component - 16] - expected.view.preViewTranslation[component - 16]);
    }

    void ReportFailure(std::string_view check, std::uint64_t sequence, afw::Camera const* camera = nullptr,
                       afw::Camera const* expected = nullptr, int component = -1, float delta = 0.0f) {
        if (++failures_[{nextEye_, check}] != 1) return;
        std::string line = "[AFW-CHECK] requestedFullEye=" + std::to_string(nextEye_) +
            " colourSequence=" + std::to_string(sequence) + " check=" + std::string(check);
        if (component >= 0) line += " component=" + std::to_string(component) + " delta=" + std::to_string(delta);
        if (camera) line += " a=" + std::to_string(camera->a) + " b=" + std::to_string(camera->b);
        if (expected) line += " referenceA=" + std::to_string(expected->a) + " referenceB=" + std::to_string(expected->b);
        Log(line);
    }

    static afw::Depth DepthOf(afw_depth::capture::EyeDepth const& input) {
        return {input.worldCopy->view.Get(), input.finalCopy->view.Get(), input.foregroundClear};
    }

    Frame Warp(int eye, bool single, ID3D11Texture2D* colour, afw_depth::capture::EyeDepth const& input,
               bool contiguous, afw::NearLayer const* nearLayer = nullptr, bool reprojectHistory = false,
               char const** failure = nullptr, afw::RenderGrid const* grid = nullptr) {
        auto* warped = warp_.Run(host_.context, colour, DepthOf(input), reference_[eye], reference_[1 - eye], eye, contiguous,
                                 nearLayer, reprojectHistory, failure, grid);
        if (warped) {
            nextEye_ = 1 - eye;
            lastEye_ = eye;
        }
        return {warped, colour, eye, single, nearLayer != nullptr};
    }

    Renderer host_{};
    afw::Warp warp_;
    std::uint64_t world_{};   // research/78 "AFW with DLSS"
    afw::Camera reference_[2];
    afw::Camera lastReal_[2];   // mode 5: the camera of each eye's last real image (the warp's history)
    afw::Camera stereoRef_[2];  // mode 5's camera log: the last rendered pair's cameras
    std::uint64_t stereoRefMs_{}, cameraLogMs_{};
    bool haveReal_[2]{};
    bool ready_{}, announced_{}, foregroundPending_{};
    int nextEye_{}, lastEye_{-1};
    int lastMode_{};
    std::uint64_t window_{}, lastPair_{}, lastPairMs_{};
    UINT lastPairWidth_{}, lastPairHeight_{};
    unsigned long long lastCullCount_{};
    unsigned long long lastClears_{};   // research/78 "Effects that write no depth": black near renders at the last line
    unsigned long long lastInEngineWarps_{};
    unsigned long long lastInEngineAdmitted_{};
    unsigned long long lastInEngineFails_{};
    unsigned frames_{}, warped_{}, single_{}, foreground_{}, rejected_{}, missing_{};
    unsigned historyPairs_{}, historyMovingPairs_{};
    std::map<std::pair<int, std::string_view>, unsigned> failures_;
    bool measuredSource_{};
    float lastPosition_[3]{}, lastOrientation_[4]{};
    std::uint64_t lastHeadMs_{}, headsetWindowMs_{};
    std::array<unsigned, 3> headsetCounts_[2]{};
};

Controller& Instance() {
    // As with the other render diagnostics, leave D3D release out of the DLL loader's detach path.
    static auto& controller = *new Controller;
    static bool registered = false;
    if (!registered) {
        registered = true;
        mevr::d3d11::resources::Register("AlternateEyeController", [] { Instance().ShutdownGpu(); });
    }
    return controller;
}

} // namespace

int FrameMode() noexcept {
    auto const& settings = afw_depth::CurrentSettings();
    int mode = !settings.on && !settings.temporalJitter ? settings.alternateFrameWarp : 0;
#if defined(MEVR_STEREO_NGX)
    // research/78 "AFW with DLSS": DLSS SR turned the guides and the jitter on by itself; only the moving hybrid (5)
    // reconstructs its whole eye, so the hybrid runs as 5 with it.
    if (!mode && settings.dlssDrivesGuides && afw_depth::AlternateEyeSrWanted()) mode = 5;
#endif
    return mode;
}

bool UnionWindowWanted() noexcept {
    auto const& settings = afw_depth::CurrentSettings();
    return settings.alternateFrameWarp == 5 && settings.alternateFrameWarpUnion;
}

bool DlssEyeWanted() noexcept {
#if defined(MEVR_STEREO_NGX)
    return afw_depth::AlternateEyeSrWanted() && !inEngineWarp.load(std::memory_order_relaxed);
#else
    return false;
#endif
}

Frame Render(Renderer const& renderer, int mode, bool eligible, bool freshPair, int pass0Eye, std::uint64_t sequence,
             ID3D11Texture2D* pass0, ID3D11Texture2D* backbuffer, std::uint64_t world) {
    Frame const frame = Instance().Render(renderer, mode, eligible, freshPair, pass0Eye, sequence, pass0, backbuffer, world);
    // research/78 "The effects' depth under the hybrid": the near render's frame puts the full eye in pass 0 whichever eye it
    // is, so the effects read by eye took the other eye's depth on every frame the right eye was full (the owner's PS VR2
    // run, 2026-12-10: a biotic's light on the off hand). A frame without the near render keeps pass = eye.
    if (frame.foreground) eyeDepthPasses = HybridEyeDepthPasses(frame.actualEye, frame.warped != nullptr);
    return frame;
}

void RecordHeadset(Renderer const& renderer, Output output, float const (&position)[3], float const (&orientation)[4]) {
    Instance().RecordHeadset(renderer, output, position, orientation);
}

void Reset() noexcept {
    Instance().Reset();
}

} // namespace mevr::host::alternate_eye
