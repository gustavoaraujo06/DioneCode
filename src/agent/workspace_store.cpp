#include "agent/workspace_store.h"

#include "core/paths.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

namespace dione::agent {
namespace fs = std::filesystem;
using nlohmann::json;

std::vector<WorkspaceEntry> LoadWorkspaces()
{
    std::vector<WorkspaceEntry> out;
    std::ifstream f(core::WorkspacesPath());
    if (!f) return out;

    json j;
    try { f >> j; }
    catch (...) { return out; }
    if (!j.is_array()) return out;

    for (const auto& e : j)
    {
        if (!e.is_object()) continue;
        WorkspaceEntry w;
        w.path = e.value("path", std::string());
        if (w.path.empty()) continue;
        w.lastOpened       = e.value("lastOpened", std::string());
        w.systemPrompt     = e.value("systemPrompt", w.systemPrompt);
        w.maxIterations    = e.value("maxIterations", w.maxIterations);
        w.permissionMode   = e.value("permissionMode", w.permissionMode);
        w.enabledToolsMask = e.value("enabledToolsMask", w.enabledToolsMask);
        out.push_back(std::move(w));
    }
    return out;
}

bool SaveWorkspaces(const std::vector<WorkspaceEntry>& entries)
{
    json arr = json::array();
    for (const auto& w : entries)
    {
        json e;
        e["path"]             = w.path;
        e["lastOpened"]       = w.lastOpened;
        e["systemPrompt"]     = w.systemPrompt;
        e["maxIterations"]    = w.maxIterations;
        e["permissionMode"]   = w.permissionMode;
        e["enabledToolsMask"] = w.enabledToolsMask;
        arr.push_back(std::move(e));
    }

    std::ofstream f(core::WorkspacesPath(), std::ios::trunc);
    if (!f) return false;
    f << arr.dump(2);
    return static_cast<bool>(f);
}

std::string WorkspaceName(const std::string& path)
{
    if (path.empty()) return "workspace";
    // filename() of a path ending in a separator is empty, so strip trailing
    // separators first.
    std::string p = path;
    while (!p.empty() && (p.back() == '\\' || p.back() == '/'))
        p.pop_back();
    std::string name = fs::path(p).filename().string();
    return name.empty() ? p : name;
}

} // namespace dione::agent
