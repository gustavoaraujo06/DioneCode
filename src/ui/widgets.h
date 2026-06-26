#pragma once
#include "imgui.h"

// The dione widget kit: hand-drawn, gamesense/skeet-styled building blocks.
// All of these read the configurable accent (ui::Accent) and the shared palette
// from style.h, so reskinning is a one-line change.

namespace dione::ui {

// ---- containers ------------------------------------------------------------
// A top-level window: near-black panel, two-tone border, an animated rainbow
// strip across the top edge, and a floating title label. Movable/resizable.
// Use like ImGui::Begin/End — ALWAYS pair with EndWindow():
//     if (ui::BeginWindow("dione", {600,480})) { ...content... }
//     ui::EndWindow();
bool BeginWindow(const char* title, ImVec2 size = ImVec2(0, 0));
void EndWindow();

// A bordered inner section with a floating label that breaks the top border
// (the classic gamesense "groupbox"). size.y <= 0 auto-fits to content.
void BeginGroupBox(const char* label, ImVec2 size = ImVec2(0, 0));
void EndGroupBox();

// ---- widgets ---------------------------------------------------------------
bool Checkbox(const char* label, bool* v);
bool SliderInt(const char* label, int* v, int lo, int hi, const char* fmt = "%d");
bool SliderFloat(const char* label, float* v, float lo, float hi, const char* fmt = "%.2f");
bool Combo(const char* label, int* idx, const char* const items[], int count);
bool Button(const char* label, ImVec2 size = ImVec2(0, 0));
bool ColorEdit(const char* label, float col[4]);
bool Keybind(const char* label, int* key); // *key is an ImGuiKey; click then press

// Small dim text helper for sub-option captions.
void Caption(const char* text);

// ---- icon tab-rail ---------------------------------------------------------
void BeginTabRail(float width = 54.0f);
void EndTabRail();
// One icon button (pass a Font Awesome glyph macro, e.g. ICON_FA_GEAR).
bool TabRailButton(const char* icon, bool selected);

} // namespace dione::ui
