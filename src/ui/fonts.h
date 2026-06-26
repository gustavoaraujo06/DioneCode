#pragma once
#include "imgui.h"

namespace dione::ui {

namespace Fonts {
// The primary font: Segoe UI with Font Awesome 6 (solid) merged in, so the same
// font renders both text and icon glyphs. ImGui 1.92 rasterizes dynamically, so
// push it at a larger size for crisp big icons (see metric below).
inline ImFont* Default  = nullptr;
inline ImFont* Bold     = nullptr; // Segoe UI Bold — markdown emphasis / headings
inline ImFont* Mono     = nullptr; // Consolas — code blocks / inline code
inline float   BaseSize = 14.0f; // text size
inline float   MonoSize = 14.0f; // code text size
inline float   RailIcon = 22.0f; // size to PushFont() the rail icons at
} // namespace Fonts

// Build the font atlas. Call once after ImGui::CreateContext() and before the
// renderer backend is initialized. Falls back to the built-in font if Segoe UI
// or the icon asset can't be found, so it never fails hard.
void LoadFonts();

} // namespace dione::ui
