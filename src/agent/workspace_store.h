#pragma once

// Workspace registry: the list of folders the user has added as agent workspaces,
// each with its own agent settings. Persisted as JSON to
// %APPDATA%\DioneCode\workspaces.json. A workspace is identified by its absolute
// folder path; its display name is the path's last component.

#include <string>
#include <vector>

namespace dione::agent {

struct WorkspaceEntry
{
    std::string path;                 // absolute folder path (identity)
    std::string lastOpened;           // ISO-8601 timestamp; list sorted most-recent-first

    // Per-workspace agent settings (defaults mirror the previous AgentView).
    std::string systemPrompt = "You are a helpful coding assistant. You have access to file "
                               "tools and a shell to help the user accomplish their task.";
    int  maxIterations    = 15;
    int  permissionMode   = 0;        // agent::PermissionMode value
    int  enabledToolsMask = 0xFF;     // bitmask over AllTools()
};

std::vector<WorkspaceEntry> LoadWorkspaces();
bool                        SaveWorkspaces(const std::vector<WorkspaceEntry>& entries);

// Display name = the last component of the absolute path (e.g.
// "C:\dev\freedomit\freedom.gerenciador" -> "freedom.gerenciador").
std::string WorkspaceName(const std::string& path);

} // namespace dione::agent
