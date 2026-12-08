// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

// Colour correction for what the headset shows of the game: the world eye images and the game's UI on the
// HUD panel (research/27). Game-independent: the settings, the presets, which headset gets which, and a CPU
// reference of the shader (ShaderPrelude), so the math is tested offline (tests/Main.cpp) and the shader
// checked against it (tools/colour-preview).
//
// Every operation works on sRGB-ENCODED values in [0, 1]: the 8-bit numbers the game writes to its UNORM
// backbuffer, the eye swapchain holds, and a streaming encoder compresses. They are roughly perceptual, the
// space Virtual Desktop's gamma slider and OpenXR Toolkit (on a UNORM swapchain) work in, and the space the
// dither has to be in (the 8-bit quantisation happens there). A linear source (the float HDR backbuffer, an
// _SRGB view) is encoded first and decoded after, so the same settings look the same on both paths.
//
// In order:
//   1. black level   x = (x + black) / (1 + black)      white stays white; < 0 deepens (inputs at or below
//                                                       -black become black), > 0 lifts the blacks
//   2. brightness    x = x * brightness * gain[c]       a gain per channel (white balance) times one for all;
//                                                       above 1 the brightest steps clip
//   3. mid-tones     x = x ^ (1 / gamma)                gamma < 1 darkens the mid-tones (Virtual Desktop's
//                                                       direction: its 0.7 is a "deeper" picture)
//   4. contrast      x = x + t * (smoothstep(x) - x)    an S-curve through black, mid-grey (0.5) and white;
//                    t = 2 * (contrast - 1)             contrast = the slope at mid-grey (1.1: 10% steeper)
//                                                       (OpenXR Toolkit's idea, on luma there; NOTICE.md)
//   5. saturation    x = Y + (x - Y) * saturation       around Rec.709 luma Y' of the encoded values
// then clamp to [0, 1], and add triangular dither (+-`dither` 8-bit steps) before the 8-bit store.
// Neutral (every value at its identity) is detected and skips the correction entirely.
namespace mevr::vr::colour {

struct Settings {
    float brightness = 1.0f;  // 0.5 .. 1.5
    float contrast = 1.0f;    // 0.5 .. 1.5
    float saturation = 1.0f;  // 0 .. 2
    float gamma = 1.0f;       // mid-tones, 0.5 .. 2
    float black = 0.0f;       // black level, -0.2 .. 0.2
    std::array<float, 3> gain{1.0f, 1.0f, 1.0f};  // red, green, blue, 0.5 .. 1.5
};

// Within half a slider step of the identity everywhere: no correction at all (the raw path).
bool IsNeutral(Settings const& s);
// Into the ranges above (non-finite values become the identity).
Settings Clamped(Settings s);

enum class Profile {
    Auto,     // the headset's own: Quest for streamed Quest headsets, Neutral for the rest
    Neutral,  // no correction
    Quest,    // "Quest streamed": Quest 3, 3S, Pro, 2 over Link, Air Link, Steam Link or Virtual Desktop
    Vivid,    // stronger than Quest, for any headset
    Custom,   // the player's own values (per headset)
};
char const* Name(Profile p);   // "auto", "neutral", "quest", "vivid", "custom"
char const* Label(Profile p);  // for the menu
std::optional<Profile> ParseProfile(std::string_view text);  // case-insensitive; "quest streamed" too

// The built-in values of Neutral, Quest and Vivid (Auto and Custom: Neutral's).
Settings Preset(Profile p);

// ---- Which headset ------------------------------------------------------------------------------------
enum class Display {
    Unknown,        // nothing known about it: neutral
    QuestStreamed,  // a Quest (LCD) fed through a video stream (Link, Air Link, Steam Link, Virtual Desktop, ALVR)
    Oled,           // PS VR2 and other OLED panels: neutral
    Wired,          // a known headset that isn't streamed (Rift, Index, Vive...): neutral
};
struct Detection {
    Display display = Display::Unknown;
    Profile automatic = Profile::Neutral;  // what Auto means for it
    std::string why;                       // for the log and the menu
};
// From xrGetInstanceProperties' runtimeName and xrGetSystemProperties' systemName. SteamVR names the system
// "SteamVR/OpenXR : <tracking system>": playstation_vr2, oculus (a Meta headset through Link, Virtual Desktop's
// SteamVR driver or ALVR), vrlink (Steam Link), lighthouse...; Meta's runtime "Meta Quest 3", "Oculus Quest2";
// Virtual Desktop's (runtime VirtualDesktopXR) the headset's product name.
Detection Detect(std::string_view runtimeName, std::string_view systemName);
// A headset in SteamVR's own direct mode: SteamVR's runtime naming a tracking system that isn't streamed (the PS VR2,
// lighthouse, a WMR headset through SteamVR, a driver we don't know). SteamVR holds the GPU there for a few ms after
// xrEndFrame, and a render thread spinning for occlusion results waits it out: ME2's query waits are off by default on
// these (research/125 section 7c, the owner's PS VR2 trial 2026-12-08). False for a streamed one, another runtime, or
// before the system is known.
bool WiredSteamVr(std::string_view runtimeName, std::string_view systemName);

// The headset's own settings section, [Colour.<key>]: the system name made safe (as the calibration's key
// spells it), with the runtime in front when the system name doesn't already say it (Meta's runtime and
// Virtual Desktop's report the same Quest name). Empty when the system isn't known.
std::string HeadsetKey(std::string_view runtimeName, std::string_view systemName);

// ---- HDR: the tonemap of a float (scRGB) source --------------------------------------------------------------
// With the game rendering its HDR range (GamerSettings [HDR] DesiredRange = DynamicRange_HDR10_Float: a float
// scRGB backbuffer), Halcyon's eye blit maps the scene's paper white to 1.0 and then clips each pixel to 1.0
// (hue-preserving: divided by its largest channel), so highlights lose their gradation and the picture reads flat.
// A curve takes the clip's place: MEVR_TONE(c) in ToEye, defined by the prelude, linear in and linear [0, 1] out,
// before the hardware's sRGB encode and the grade above. Only a linear source gets the curve: an 8-bit source
// never exceeds 1 and keeps the clip, which is the identity there.
//   clip      Halcyon's own: c / max(1, max channel)
//   aces      the ACES fit (Narkowicz 2015): paper white 1.0 -> 0.80, highlights roll off to 1 by ~16
//   hable     Uncharted 2's filmic curve (with its exposure bias of 2), normalised so that `white` reaches 1.0;
//             paper white 1.0 -> 0.54
//   reinhard  the extended Reinhard x (1 + x / white^2) / (1 + x): `white` reaches 1.0
// `exposure` is in stops (-3 .. 3), applied before the curve; `white` is a linear value (1 .. 16; the game's
// brightest reconstructed highlight is MaxReconstructedNits / PaperWhiteNitsScene, 4 on this install).
// How the curve is applied (research/27 section 7d: per channel, the ACES fit turned the frame's oranges red and
// raised their saturation; the float frame is also more saturated than the game's own SDR pass leaves it):
//   hue    0 .. 1 (1): the curve on the pixel's largest channel, the pixel scaled by the ratio (hue and chroma
//          kept), blended with the per-channel result (0: per channel as before)
//   desat  0 .. 1 (0.15): the path to white of a hue-kept pixel, toward the curve's grey by
//          1 - 1 / (1 + desat * (largest channel - its curve)): the sun goes white, not yellow
//   sat    0 .. 1 (0.7): the scene's chroma before the curve (linear, toward Rec. 709 luminance); 0.7 is the
//          game's own SDR pass's saturation at the reference scene (research/27 7d), 1 the scene's
// Keys toneHue, toneDesat, toneSat.
enum class Tonemap { Clip, Aces, Hable, Reinhard };
struct Hdr {
    Tonemap tonemap = Tonemap::Clip;
    float exposure = 0.0f;  // stops
    float white = 4.0f;     // hable and reinhard
    float hue = 1.0f;       // toneHue
    float desat = 0.15f;    // toneDesat
    float sat = 0.7f;       // toneSat
};
char const* Name(Tonemap t);  // "clip", "aces", "hable", "reinhard"
std::optional<Tonemap> ParseTonemap(std::string_view text);  // case-insensitive; "off" and "none" = clip
Hdr ClampedHdr(Hdr h);
bool TonemapActive(Hdr const& h);  // a curve other than clip: the shader variants must run

// ---- Settings file ----------------------------------------------------------------------------------------
// [Colour] (any headset) and [Colour.<key>] (this one): keys profile, brightness, contrast, saturation, gamma,
// black, gainR, gainG, gainB, tonemap, exposure, white, toneHue, toneDesat, toneSat; and in [Colour] only:
// compare (1: show the uncorrected
// picture), dither (8-bit steps, 0: off). The headset's own section wins key by key. Keys are lower-case here.
using Section = std::map<std::string, std::string>;
struct Resolved {
    Profile chosen = Profile::Auto;      // what the file says
    Profile effective = Profile::Neutral; // Auto resolved, never Auto
    Settings settings;                   // what is applied (Clamped; Neutral's for Neutral)
    Settings custom;                     // the Custom values (also when another profile is chosen)
    bool compare = false;                // [Colour] compare
    float dither = 0.5f;                 // 8-bit steps, 0 .. 2
    Hdr hdr;                             // the tonemap (ClampedHdr)
};
Resolved Resolve(Section const& common, Section const& headset, Detection const& detection);
// Lower-cased keys, trimmed values, from "key=value" lines (GetPrivateProfileSection's output, ';' comments).
Section ParseSection(std::string_view lines);

// ---- The shader and its CPU reference -----------------------------------------------------------------------
// cbuffer MevrColour : register(b1), as the shader reads it.
struct Constants {
    float tone[4];       // black, 1 / gamma, contrast weight t, saturation
    float gain[4];       // gain * brightness per channel, 0
    float misc[4];       // dither amplitude (in [0, 1] units), linear source (1/0), exposure multiplier, white
    std::uint32_t seed[4];  // dither seed (per eye), tonemap (0 clip, 1 aces, 2 hable, 3 reinhard), 0, 0
    float hdr[4];        // tone hue blend, tone desat (the path to white), tone sat (before the curve), 0
};
static_assert(sizeof(Constants) == 80);
Constants MakeConstants(Settings const& s, float ditherSteps, bool linearSource, std::uint32_t seed);
Constants MakeConstants(Settings const& s, float ditherSteps, bool linearSource, std::uint32_t seed, Hdr const& hdr);

// HLSL to put in front of a shader: the cbuffer at b1, MevrColourIn(colour, pixel, linear), and the hooks
// MEVR_EYE_OUT(c, pos) (Halcyon's eye blit: c from ToEye, linear per the cbuffer), MEVR_PANEL_OUT(c, pos)
// (the HUD panel: unpremultiplied linear rgb) and MEVR_TONE(c) (ToEye's clip of a float source, replaced by the
// tonemap). A shader without the prelude defines them as the identity (and the clip).
char const* ShaderPrelude();

using Rgb = std::array<float, 3>;
// MEVR_TONE's reference: the clip for an encoded source or tonemap clip, else exposure then the curve.
Rgb Tone(Constants const& k, Rgb linear);
float Encode(float linear);   // sRGB, exact piecewise
float Decode(float encoded);
// Steps 1-5 on encoded values, from the constants (MevrGrade).
Rgb Grade(Constants const& k, Rgb x);
// The dither's noise at a pixel: triangular in (-1, 1), mean 0 (MevrDither before the amplitude).
float Dither(std::uint32_t x, std::uint32_t y, std::uint32_t seed);
// The whole shader for one pixel (MevrColourIn): encode if linear, grade, dither, decode if linear.
Rgb Correct(Constants const& k, Rgb c, std::uint32_t x, std::uint32_t y, bool linear);
// The 8-bit store (round to nearest).
std::uint8_t ToUnorm8(float v);

} // namespace mevr::vr::colour
