#pragma once

// Agent / workspace view: configure the sandbox root, permission mode, and
// enabled tools. Run the agent loop and see tool calls rendered as cards
// in the transcript alongside the chat messages.

#include "agent/agent_loop.h"
#include "agent/permissions.h"
#include "agent/workspace.h"
#include "net/openrouter.h"

#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace dione::app {

class AgentView
{
public:
    AgentView();
    ~AgentView();

    void Render(bool apiKeySet, const net::RequestConfig& requestCfg,
                const std::string& apiKey);

    const agent::PermissionGate& Gate() const { return gate_; }
    agent::PermissionGate& Gate() { return gate_; }

    // Called once per frame by App to drain the thread-safe event queue into
    // the UI-thread-only eventLog_. Also detects agent completion.
    void DrainEvents();

private:
    void RenderConfig();
    void RenderToolLog();
    void SendAgentMessage();
    void StopAgent();

    // Agent config
    std::string workspaceRoot_ = "";
    std::string systemPrompt_  = "You are a helpful coding assistant. You have access to file "
                                  "tools and a shell to help the user accomplish their task.";
    int maxIterations_ = 15;
    int enabledToolsMask_ = 0xFF; // bitmask, all enabled by default

    // Agent state
    agent::PermissionGate     gate_;
    agent::Workspace          ws_;
    std::string               agentInput_;  // user prompt / instruction

    // Thread-safe event queue: the agent thread writes here, the UI drains it.
    std::mutex                       agentMtx_;
    std::vector<agent::AgentEvent>   pendingEvents_;
    std::vector<agent::AgentEvent>   eventLog_;  // UI-thread-only after DrainEvents
    std::thread                      agentThread_;
    std::atomic<bool>                agentCancel_{ false };
    std::atomic<bool>                agentRunning_{ false };

    // Cached from last Render call for background send
    std::string        cachedApiKey_;
    net::RequestConfig cachedRequestCfg_;
};

} // namespace dione::app
