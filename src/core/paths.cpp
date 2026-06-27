#include "core/paths.h"

#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h> // SHGetKnownFolderPath

namespace fs = std::filesystem;

namespace dione::core {
namespace {

fs::path RoamingAppData()
{
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &raw)) && raw)
    {
        fs::path p(raw);
        CoTaskMemFree(raw);
        return p;
    }
    if (raw) CoTaskMemFree(raw);
    return fs::path("."); // last-resort fallback
}

} // namespace

fs::path AppDataDir()
{
    fs::path dir = RoamingAppData() / "DioneCode";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path SettingsPath() { return AppDataDir() / "settings.json"; }
fs::path KeyPath()      { return AppDataDir() / "key.dat"; }

fs::path HistoryDir()
{
    fs::path dir = AppDataDir() / "history";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

fs::path WorkspacesPath() { return AppDataDir() / "workspaces.json"; }

fs::path WorkspaceConversationsDir(const std::string& workspacePath)
{
    // Encode the absolute path into a single filesystem-safe folder name, e.g.
    // "C:\dev\freedomit\freedom.gerenciador" -> "C--dev-freedomit-freedom.gerenciador".
    std::string encoded;
    encoded.reserve(workspacePath.size());
    for (char c : workspacePath)
    {
        if (c == '\\' || c == '/' || c == ':')
            encoded += '-';
        else
            encoded += c;
    }
    if (encoded.empty()) encoded = "default";

    fs::path dir = AppDataDir() / "workspaces" / encoded;
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

} // namespace dione::core
