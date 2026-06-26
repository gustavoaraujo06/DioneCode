#pragma once

namespace dione::ui {

// Applies the dione (gamesense/skeet-inspired) style to the current ImGui context.
// Most widget visuals are hand-drawn in widgets.cpp; this sets the global palette,
// rounding and spacing for the paths ImGui still draws itself (popups, scrollbars,
// text selection, separators).
// Call once after ImGui::CreateContext().
void ApplyTheme();

} // namespace dione::ui
