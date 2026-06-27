#pragma once

// Resolves the per-user data directory (%APPDATA%\DioneCode) and the paths of the
// files DioneCode persists there. Directories are created on demand.

#include <filesystem>

namespace dione::core {

std::filesystem::path AppDataDir();    // %APPDATA%\DioneCode (created if missing)
std::filesystem::path SettingsPath();  // <AppDataDir>\settings.json
std::filesystem::path KeyPath();       // <AppDataDir>\key.dat (DPAPI blob)
std::filesystem::path HistoryDir();    // <AppDataDir>\history (created if missing)
std::filesystem::path WorkspacesPath();// <AppDataDir>\workspaces.json

// Per-workspace conversation directory, keyed by the workspace's absolute path
// (encoded so the path is filesystem-safe): <AppDataDir>\workspaces\<encoded>.
// Created on demand.
std::filesystem::path WorkspaceConversationsDir(const std::string& workspacePath);

} // namespace dione::core
