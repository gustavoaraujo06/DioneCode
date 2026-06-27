#pragma once

// Agent view: a three-screen flow modelled on opencode / Claude Code.
//   1. Workspaces   — a grid of folder cards; add a new folder or open one.
//   2. Conversations — the chosen workspace's saved conversations (resume / new).
//   3. Chat          — an agentic chat window: prompt -> tool-calling loop, with
//                      tool calls rendered inline and the transcript persisted.
//
// The conversation (conv_) is the single source of truth for display, persistence
// AND the API context sent to the agent loop each turn.

#include "agent/agent_loop.h"
#include "agent/permissions.h"
#include "agent/workspace_store.h"
#include "chat/conversation.h"
#include "chat/markdown.h"
#include "net/openrouter.h"

#include <atomic>
#include <filesystem>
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

    // Called once per frame by App: drains the thread-safe event queue into the
    // conversation and detects agent completion.
    void DrainEvents();

private:
    enum class Screen { Workspaces, Conversations, Chat };

    // ---- screens ----
    void RenderWorkspaceGrid();
    void RenderConversationList();
    void RenderChatScreen();
    void RenderTranscript();
    void RenderComposer();
    void RenderToolCallCard(const chat::ToolCall& tc, int idx);
    void RenderSettingsPopup(agent::WorkspaceEntry& ws);

    // ---- workspace ops ----
    void AddWorkspaceFromPicker();
    void OpenWorkspace(int index);
    void RemoveWorkspace(int index);
    void PersistWorkspaces();
    agent::WorkspaceEntry* ActiveWorkspace();

    // ---- conversation ops ----
    void RefreshConversations();
    void NewConversation();
    void LoadConversationFile(const std::filesystem::path& path);
    void SaveCurrentConversation();

    // ---- agent turn ----
    bool HandleComposerInput();
    void SendAgentMessage();
    void StopAgent();
    void FinalizeTurn();
    std::vector<net::ChatMessage> BuildApiMessages() const;

    // ---- state ----
    Screen screen_ = Screen::Workspaces;

    std::vector<agent::WorkspaceEntry> workspaces_;
    int activeWs_ = -1;

    // Conversation (single source of truth).
    chat::Conversation                 conv_;
    std::filesystem::path              currentConvFile_;
    std::string                        input_;
    bool                               scrollToBottom_ = false;

    struct ConvEntry { std::filesystem::path path; std::string title; };
    std::vector<ConvEntry>             convFiles_;
    std::filesystem::path              renamingConv_;
    std::string                        renameBuf_;

    struct MdCache { size_t contentLen = 0; std::vector<chat::Block> blocks; };
    std::vector<MdCache>               mdCache_;

    // Permission gate + agent worker thread.
    agent::PermissionGate              gate_;
    std::mutex                         agentMtx_;
    std::vector<agent::AgentEvent>     pendingEvents_;
    std::thread                        agentThread_;
    std::atomic<bool>                  agentCancel_{ false };
    std::atomic<bool>                  agentRunning_{ false };
    std::atomic<bool>                  agentFinished_{ false };

    // Cached from the last Render() for the background send.
    std::string        cachedApiKey_;
    net::RequestConfig cachedRequestCfg_;
    bool               apiKeySet_ = false;
};

} // namespace dione::app
