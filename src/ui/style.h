#pragma once
// Central palette, configurable accent, and small color helpers for the kit.
// Header-only: the accent lives in a shared inline function-local static so every
// translation unit reads/writes the same value.

#include "imgui.h"

namespace dione::ui {

// ---- color construction ----------------------------------------------------
inline ImVec4 RGBA(int r, int g, int b, int a = 255)
{
    return ImVec4(r / 255.0f, g / 255.0f, b / 255.0f, a / 255.0f);
}

inline ImU32 U32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }

inline ImVec4 WithAlpha(ImVec4 c, float a) { c.w = a; return c; }

inline ImVec4 Lighten(const ImVec4& c, float t)
{
    return ImVec4(c.x + (1.0f - c.x) * t, c.y + (1.0f - c.y) * t,
                  c.z + (1.0f - c.z) * t, c.w);
}
inline ImVec4 Darken(const ImVec4& c, float t)
{
    return ImVec4(c.x * (1.0f - t), c.y * (1.0f - t), c.z * (1.0f - t), c.w);
}

// Mix a -> b by t in [0,1].
inline ImVec4 Mix(const ImVec4& a, const ImVec4& b, float t)
{
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
                  a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
}

// ---- palette (blacker, gamesense-style) ------------------------------------
namespace col {
inline const ImVec4 WindowBg     = RGBA(0x0A, 0x0A, 0x0C); // near-pure black panel
inline const ImVec4 GroupBg      = RGBA(0x0E, 0x0E, 0x11); // inner groupbox fill
inline const ImVec4 FrameBg      = RGBA(0x13, 0x13, 0x16); // inputs / combos
inline const ImVec4 FrameHover   = RGBA(0x17, 0x17, 0x1B);
inline const ImVec4 FrameActive  = RGBA(0x1C, 0x1C, 0x21);
inline const ImVec4 BorderOuter  = RGBA(0x00, 0x00, 0x00);
inline const ImVec4 BorderInner  = RGBA(0x26, 0x26, 0x2C); // subtle bevel highlight
inline const ImVec4 Text         = RGBA(0xC4, 0xC4, 0xC8);
inline const ImVec4 TextDim      = RGBA(0x6A, 0x6A, 0x70);
inline const ImVec4 TextBright   = RGBA(0xF0, 0xF0, 0xF2);
inline const ImVec4 Track        = RGBA(0x1E, 0x1E, 0x23); // slider track / off state
} // namespace col

// ---- configurable accent (default gamesense magenta) -----------------------
inline ImVec4& AccentRef()
{
    static ImVec4 accent = RGBA(0xC6, 0x4D, 0xEE); // #C64DEE
    return accent;
}
inline ImVec4 Accent()                       { return AccentRef(); }
inline void   SetAccent(const ImVec4& c)     { AccentRef() = c; }

// ---- rainbow ---------------------------------------------------------------
// Hue-cycling color. `t` is usually ImGui::GetTime(); `offset` shifts the hue
// (0..1) so adjacent segments span the spectrum.
inline ImVec4 RainbowHue(float t, float offset = 0.0f)
{
    float h = t + offset;
    h -= (float)(int)h;            // frac
    if (h < 0.0f) h += 1.0f;
    return ImColor::HSV(h, 0.65f, 1.0f).Value;
}

// ---- shared metrics --------------------------------------------------------
namespace metric {
inline constexpr float RainbowThickness = 2.0f;
inline constexpr float WindowRounding    = 4.0f;
inline constexpr float GroupRounding     = 3.0f;
inline constexpr float FrameRounding     = 2.0f;
inline constexpr float WindowPad         = 10.0f;
inline constexpr float GroupPad          = 14.0f;
inline constexpr float RowHeight         = 20.0f;
} // namespace metric

} // namespace dione::ui
