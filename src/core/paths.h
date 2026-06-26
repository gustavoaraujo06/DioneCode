#pragma once

// Resolves the per-user data directory (%APPDATA%\DioneCode) and the paths of the
// files DioneCode persists there. Directories are created on demand.

#include <filesystem>

namespace dione::core {

std::filesystem::path AppDataDir();    // %APPDATA%\DioneCode (created if missing)
std::filesystem::path SettingsPath();  // <AppDataDir>\settings.json
std::filesystem::path KeyPath();       // <AppDataDir>\key.dat (DPAPI blob)
std::filesystem::path HistoryDir();    // <AppDataDir>\history (created if missing)

} // namespace dione::core
