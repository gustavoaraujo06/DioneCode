#pragma once
#include <functional>

namespace dione {

// Runs a Win32 + Direct3D11 + Dear ImGui application loop until the window
// is closed. `render` is called once per frame, between ImGui::NewFrame() and
// ImGui::Render() — put all your ImGui:: calls there.
//
// The window is created borderless (no native title bar) but still natively
// resizable, snappable and maximizable: the UI layer draws its own title bar and
// drives it through dione::host below.
//
// Returns the process exit code (0 on success).
int RunApp(const wchar_t* title, int width, int height,
           const std::function<void()>& render);

// Custom-frame controls for the borderless window. The UI draws a title bar each
// frame and tells the host which band is draggable (caption) and which sub-rect is
// an interactive control that must NOT drag the window. Coordinates are in client
// space (== ImGui main-viewport space, origin at the top-left of the window).
namespace host {

// Height (px) of the draggable caption band measured from the top of the window.
void SetTitleBarHeight(float px);

// Mark a client-space rectangle inside the caption band as interactive (window
// buttons, menus): clicks there reach the UI instead of dragging the window. Call
// every frame after laying out the controls; pass an empty rect if there are none.
void SetCaptionExclusion(float x0, float y0, float x1, float y1);

// Window operations, wired to the title-bar buttons.
void Minimize();
void ToggleMaximize();
void Close();
bool IsWindowMaximized();

} // namespace host

} // namespace dione
