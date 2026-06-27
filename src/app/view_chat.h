#pragma once

// Chat view: conversation sidebar + transcript with markdown rendering +
// multiline composer. Owned by App and rendered each frame.

#include "chat/conversation.h"
#include "chat/markdown.h"
#include "core/worker.h"
#include "net/openrouter.h"

#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <vector>

namespace dione::app {

class ChatView
{
public:
    using SendFn = std::function<void(std::vector<net::ChatMessage>)>;

    ChatView();
    ~ChatView();

    void Render(const std::string& modelId,
                bool apiKeySet,
                const net::CreditsResult& credits,
                bool streaming,
                const net::RequestConfig& requestCfg,
                core::Worker& worker,
                std::vector<net::ChatMessage>& messages,
                const std::string& status,
                const SendFn& onSend);

    // Called each frame by App::PumpWorker — appends stream tokens to the
    // last assistant message in the current conversation.
    void AppendToken(const std::string& text);
    void AppendReasoning(const std::string& text);
    void OnStreamDone();

    bool IsStreaming() const { return streaming_; }

    // Return the messages that should be sent to the API (all messages in the
    // conversation *except* the last empty assistant placeholder).
    std::vector<net::ChatMessage> GetOutgoingMessages() const;

    // Set a hook invoked when the active conversation is switched (New / Load), so
    // the owner can cancel any in-flight request before the conversation changes.
    void SetOnSwitch(std::function<void()> fn) { onSwitch_ = std::move(fn); }

private:
    void RenderSidebar();
    void RenderTranscript();
    void RenderComposer();
    void NewConversation();
    void LoadConversation(const std::filesystem::path& path);
    void DeleteCurrentConversation();
    bool HandleComposerInput();

    chat::Conversation conv_;
    std::string              input_;
    bool                      streaming_ = false;

    SendFn sendFn_;
    std::function<void()> onSwitch_;     // cancel in-flight request on conversation switch
    core::Worker* worker_ = nullptr;     // for Cancel() from the Stop button

    // Conversation sidebar
    std::vector<std::filesystem::path> historyFiles_;
    std::filesystem::path              currentFile_;
    std::string                        renameBuf_;
    bool                               renaming_ = false;
    std::filesystem::path              renamePath_;
    double                             lastHistoryScan_ = 0;

    // Scrolling
    bool scrollToBottom_ = false;
    float scrollTargetY_ = 0;

    // Sidebar width
    float sidebarW_ = 220;

    // Markdown block cache: one entry per message; re-parse only on content change.
    // Keyed by content length (cheap proxy for content identity — good enough for
    // a chat transcript where messages only grow during streaming).
    struct MdCache { size_t contentLen = 0; std::vector<chat::Block> blocks; };
    std::vector<MdCache> mdCache_;
};

} // namespace dione::app