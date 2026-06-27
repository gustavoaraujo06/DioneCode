#pragma once

// Native Windows file dialogs for the borderless app. Kept in the host namespace
// alongside the other platform/window helpers (see platform/dx11_app.h).

#include <optional>
#include <string>

namespace dione::host {

// Show the standard Windows "select folder" dialog. Returns the chosen absolute
// path, or std::nullopt if the user cancelled.
std::optional<std::string> PickFolder(const char* title);

} // namespace dione::host
