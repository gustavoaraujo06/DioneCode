#pragma once

// Agent loop: orchestrates tool-calling turns. When the model returns
// tool_calls, we execute each tool (with permission gating), append results
// as tool-role messages, and re-invoke the API, looping until the model
// produces a normal text response or the iteration cap is hit.

#include "agent/tools.h"
#include "agent/permissions.h"
#include "agent/workspace.h"
#include "net/openrouter.h"

#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace dione::agent {

// Events emitted by the agent loop for the UI to consume.
enum class AgentEventType
{
    ToolCallStarted,
    ToolCallResult,
    Token,           // incremental content (same as chat streaming)
    Reasoning,       // incremental reasoning
    Done,            // full turn complete (no more tool calls)
    Error,
    Status,
};

struct AgentEvent
{
    AgentEventType type;
    std::string    text;       // content / error / status
    std::string    toolName;   // for ToolCallStarted / ToolCallResult
};

using AgentEventSink = std::function<void(const AgentEvent&)>;

struct AgentConfig
{
    std::string apiKey;
    net::RequestConfig requestCfg;
    std::string model;
    std::string workspaceRoot;
    std::string systemPrompt;
    int maxIterations = 15;

    // Names of the tools the agent may use. Empty means "all tools" (the default,
    // preserving prior behaviour).
    std::vector<std::string> enabledTools;
};

// Run the agent loop on a set of initial user messages (including system prompt
// if desired). Emits events to the sink for UI updates. Blocks until complete
// or until `cancel` becomes true. Returns the final transcript.
std::vector<net::ChatMessage> RunAgentLoop(const AgentConfig& cfg,
                                           const std::vector<net::ChatMessage>& messages,
                                           PermissionGate& gate,
                                           const AgentEventSink& sink,
                                           const std::atomic<bool>& cancel);

} // namespace dione::agent