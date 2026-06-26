#pragma once

// Tool definitions and dispatch for the DioneCode agent. Each tool has a
// JSON function-calling schema and an Execute method that carries out the
// operation within the workspace sandbox.

#include <functional>
#include <string>
#include <vector>

namespace dione::agent {

struct ToolDef
{
    std::string name;
    std::string description;
    std::string parametersJson;    // JSON schema for the "parameters" field
};

// Result of a tool execution.
struct ToolResult
{
    std::string content;  // output text
    bool        error = false;
};

// All tools available to the agent. Pass the workspace root so file tools
// validate paths against the sandbox.
std::vector<ToolDef> AllTools();

// Dispatch: execute a tool by name with JSON arguments.
// workspaceRoot is the sandbox directory.
using ToolDispatchFn = std::function<
    ToolResult(const std::string& argsJson, const std::string& workspaceRoot)>;

ToolResult ExecuteTool(const std::string& name,
                       const std::string& argsJson,
                       const std::string& workspaceRoot);

} // namespace dione::agent