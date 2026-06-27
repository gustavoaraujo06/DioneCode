#include "app/view_chat.h"

#include "chat/markdown.h"
#include "core/paths.h"
#include "ui/widgets.h"
#include "ui/style.h"
#include "ui/fonts.h"
#include "IconsFontAwesome6.h"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <chrono>

namespace dione::app {
namespace fs = std::filesystem;

ChatView::ChatView()
{
    conv_ = chat::NewConversation();
    historyFiles_ = chat::ListConversations(core::HistoryDir());
    if (!historyFiles_.empty()) LoadConversation(historyFiles_.front()); // DIAG temp
}

ChatView::~ChatView() = default;

void ChatView::Render(const std::string& modelId,
                      bool apiKeySet,
                      const net::CreditsResult& credits,
                      bool streaming,
                      const net::RequestConfig& requestCfg,
                      core::Worker& worker,
                      std::vector<net::ChatMessage>& messages,
                      const std::string& status,
                      const SendFn& onSend)
{
    streaming_ = streaming;
    sendFn_ = onSend;  // store for use by HandleComposerInput
    worker_ = &worker; // store for use by Stop button

    // Periodically refresh the conversation file list
    if (ImGui::GetTime() - lastHistoryScan_ > 5.0)
    {
        historyFiles_ = chat::ListConversations(core::HistoryDir());
        lastHistoryScan_ = (float)ImGui::GetTime();
    }

    // ---- header ------------------------------------------------------------
    ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextBright));
    ImGui::TextUnformatted(modelId.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine();
    if (!apiKeySet)
        ImGui::TextDisabled("  -  no API key (set one in Settings " ICON_FA_GEAR ")");
    else if (credits.hasData)
    {
        ImGui::SameLine();
        char buf[128];
        std::snprintf(buf, sizeof buf, "  -  credits: $%.2f used", credits.usage);
        if (credits.total > 0)
        {
            std::snprintf(buf, sizeof buf, "  -  credits: $%.2f / $%.2f",
                         credits.usage, credits.total);
        }
        ImGui::TextDisabled("%s", buf);
    }
    ImGui::Dummy(ImVec2(0, 4));

    // ---- sidebar + transcript ----------------------------------------------

    // Horizontal split as two side-by-side child panes. (The legacy ImGui::Columns
    // API does not clip child windows to the column, which collapsed the transcript;
    // explicit child sizes keep each pane bounded.) Reserve room at the bottom for
    // the composer + status line so the transcript never overlaps them.
    const float composerH = 64.0f                                 // input box
                          + ImGui::GetFrameHeightWithSpacing()    // Send/Stop button row
                          + ImGui::GetStyle().ItemSpacing.y * 3.0f
                          + 12.0f;
    float splitH = ImGui::GetContentRegionAvail().y - composerH;
    if (splitH < 80.0f) splitH = 80.0f;

    ImGui::BeginChild("##sidebar", ImVec2(sidebarW_, splitH), false);
    RenderSidebar();
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##transcriptpane", ImVec2(0, splitH), false);
    RenderTranscript();
    ImGui::EndChild();

    // ---- separator line between transcript and composer --------------------
    ImGui::Separator();

    // ---- composer ----------------------------------------------------------
    RenderComposer();

    // ---- status line -------------------------------------------------------
    if (!status.empty())
    {
        ImGui::SameLine();
        ImGui::TextDisabled("%s", status.c_str());
    }

    // Update title from first user message
    if (conv_.title == "New conversation" && !conv_.messages.empty())
        conv_.title = chat::DeriveTitle(conv_);
}

void ChatView::AppendToken(const std::string& text)
{
    if (!conv_.messages.empty() && conv_.messages.back().role == "assistant")
        conv_.messages.back().content += text;
    else
    {
        chat::Message m;
        m.role    = "assistant";
        m.content = text;
        conv_.messages.push_back(std::move(m));
    }
    // Invalidate the cache entry for the last message (content grew)
    if (!conv_.messages.empty())
    {
        size_t idx = conv_.messages.size() - 1;
        if (idx < mdCache_.size())
            mdCache_[idx].contentLen = 0; // forces re-parse next frame
    }
    scrollToBottom_ = true;
}

void ChatView::AppendReasoning(const std::string& text)
{
    if (!conv_.messages.empty() && conv_.messages.back().role == "assistant")
        conv_.messages.back().reasoning += text;
}

void ChatView::OnStreamDone()
{
    streaming_ = false;
    // Auto-save conversation to history
    if (!currentFile_.empty())
        chat::SaveConversation(conv_, currentFile_);
    else
    {
        // First save: create a new file
        std::string stem = chat::Slugify(conv_.title);
        fs::path p = core::HistoryDir() / (stem + ".json");
        if (chat::SaveConversation(conv_, p))
            currentFile_ = p;
    }
    historyFiles_ = chat::ListConversations(core::HistoryDir());
    scrollToBottom_ = true;
}

// ---- sidebar ---------------------------------------------------------------

void ChatView::RenderSidebar()
{
    ui::BeginGroupBox("Conversations", ImVec2(0, ImGui::GetContentRegionAvail().y));

    if (ui::Button(ICON_FA_PLUS "  New", ImVec2(-FLT_MIN, 0)))
        NewConversation();

    ImGui::Dummy(ImVec2(0, 4));

    ImGui::BeginChild("##convlist", ImGui::GetContentRegionAvail(), false);
    for (const auto& p : historyFiles_)
    {
        std::string stem = p.stem().string();
        if (stem.empty()) continue;

        // Load a preview (just title) — lightweight
        bool isCurrent = (currentFile_ == p);

        ImGui::PushID(stem.c_str());

        if (renaming_ && renamePath_ == p)
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            if (ImGui::InputText("##rename", &renameBuf_,
                                 ImGuiInputTextFlags_EnterReturnsTrue))
            {
                chat::RenameConversation(p, renameBuf_);
                renaming_ = false;
                historyFiles_ = chat::ListConversations(core::HistoryDir());
            }
            if (!ImGui::IsItemFocused() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                renaming_ = false;
        }
        else
        {
            if (ImGui::Selectable(stem.c_str(), isCurrent))
                LoadConversation(p);

            // Right-click context menu
            if (ImGui::BeginPopupContextItem("##ctx"))
            {
                if (ImGui::MenuItem("Rename"))
                {
                    renaming_ = true;
                    renamePath_ = p;
                    renameBuf_ = stem;
                }
                if (ImGui::MenuItem("Delete"))
                {
                    if (isCurrent) NewConversation();
                    chat::DeleteConversation(p);
                    historyFiles_ = chat::ListConversations(core::HistoryDir());
                }
                ImGui::EndPopup();
            }
        }

        ImGui::PopID();
    }
    ImGui::EndChild();
    ui::EndGroupBox();
}

void ChatView::NewConversation()
{
    if (onSwitch_) onSwitch_();
    conv_ = chat::NewConversation();
    currentFile_.clear();
    mdCache_.clear();
    scrollToBottom_ = true;
}

void ChatView::LoadConversation(const fs::path& path)
{
    chat::Conversation loaded = chat::LoadConversation(path);
    if (!loaded.id.empty())
    {
        if (onSwitch_) onSwitch_();
        conv_ = std::move(loaded);
        currentFile_ = path;
        mdCache_.clear();
        scrollToBottom_ = true;
    }
}

void ChatView::DeleteCurrentConversation()
{
    if (!currentFile_.empty())
        chat::DeleteConversation(currentFile_);
    NewConversation();
    historyFiles_ = chat::ListConversations(core::HistoryDir());
}

// ---- transcript ------------------------------------------------------------

void ChatView::RenderTranscript()
{
    float availH = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("##transcript", ImVec2(0, availH), false,
                      ImGuiWindowFlags_AlwaysVerticalScrollbar);

    float wrapW = ImGui::GetContentRegionAvail().x;

    // Small top inset so the first role label clears the header above the pane.
    ImGui::Dummy(ImVec2(0, 4));

    for (size_t i = 0; i < conv_.messages.size(); ++i)
    {
        const auto& m = conv_.messages[i];
        bool user = (m.role == "user");

        // Role label
        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(user ? ui::Accent() : ui::col::TextDim));
        ImGui::PushFont(ui::Fonts::Bold);
        ImGui::TextUnformatted(user ? "You" : "Assistant");
        ImGui::PopFont();
        ImGui::PopStyleColor();

        ImGui::Dummy(ImVec2(0, 2));

        if (m.role == "assistant" && m.content.empty() && streaming_ &&
            i + 1 == conv_.messages.size())
        {
            ImGui::TextDisabled(ICON_FA_ROBOT "  thinking...");
        }
        else if (!m.content.empty())
        {
            // Parse and render markdown — use cache so we don't re-parse every frame
            if (i >= mdCache_.size())
                mdCache_.resize(i + 1);
            auto& cache = mdCache_[i];
            if (cache.contentLen != m.content.size() || cache.blocks.empty())
            {
                cache.blocks = chat::ParseMarkdown(m.content);
                cache.contentLen = m.content.size();
            }
            chat::RenderMarkdown(cache.blocks);
        }

        // Show reasoning if present and user content is shown
        if (!m.reasoning.empty())
        {
            static bool showReasoning = false;
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
            if (ImGui::TreeNodeEx("##reasoning", ImGuiTreeNodeFlags_SpanAvailWidth,
                                  "Reasoning"))
            {
                ImGui::PushTextWrapPos();
                ImGui::TextUnformatted(m.reasoning.c_str());
                ImGui::PopTextWrapPos();
                ImGui::TreePop();
            }
            ImGui::PopStyleColor();
        }

        ImGui::Dummy(ImVec2(0, 10));
    }

    // Auto-scroll to bottom when streaming or after new content
    if (scrollToBottom_)
    {
        ImGui::SetScrollHereY(1.0f);
        scrollToBottom_ = false;
    }

    ImGui::EndChild();
}

// ---- composer --------------------------------------------------------------

void ChatView::RenderComposer()
{
    float inputH = 64.0f;
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextMultiline("##input", &input_,
                              ImVec2(-FLT_MIN, inputH),
                              ImGuiInputTextFlags_CtrlEnterForNewLine |
                              ImGuiInputTextFlags_AllowTabInput);

    // Enter (without Ctrl) sends the message; Ctrl+Enter inserts a newline
    // (CtrlEnterForNewLine flag handles Ctrl+Enter behavior).
    if (!streaming_ &&
        ImGui::Shortcut(ImGuiKey_Enter, ImGuiInputFlags_RouteAlways) &&
        ImGui::IsItemFocused() &&
        !input_.empty())
    {
        HandleComposerInput();
    }

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);

    if (streaming_)
    {
        if (ui::Button(ICON_FA_STOP "  Stop", ImVec2(120, 0)))
        {
            if (worker_)
                worker_->Cancel();
        }
    }
    else
    {
        if (ui::Button(ICON_FA_PAPER_PLANE "  Send", ImVec2(120, 0)))
            HandleComposerInput();
    }

    ImGui::SameLine();
    ImGui::TextDisabled("Enter to send, Ctrl+Enter for new line");
}

bool ChatView::HandleComposerInput()
{
    if (streaming_) return false;

    // Trim trailing whitespace
    size_t end = input_.find_last_not_of(" \t\r\n");
    if (end == std::string::npos) { input_.clear(); return false; }
    input_.erase(end + 1);
    if (input_.empty()) return false;

    // Add user message to conversation
    chat::Message userMsg;
    userMsg.role    = "user";
    userMsg.content = input_;
    conv_.messages.push_back(userMsg);
    conv_.modifiedAt = std::chrono::system_clock::now();

    // Add placeholder assistant message
    chat::Message asstMsg;
    asstMsg.role = "assistant";
    conv_.messages.push_back(asstMsg);

    // Invalidate markdown cache for the new messages
    mdCache_.resize(conv_.messages.size());

    input_.clear();
    scrollToBottom_ = true;

    // Trigger the actual send via the stored callback
    if (sendFn_)
        sendFn_({});

    return true;
}

// ---- public helpers ---------------------------------------------------------

std::vector<net::ChatMessage> ChatView::GetOutgoingMessages() const
{
    std::vector<net::ChatMessage> out;
    // Copy all except the last message if it's an empty assistant placeholder.
    size_t n = conv_.messages.size();
    for (size_t i = 0; i < n; ++i)
    {
        const auto& m = conv_.messages[i];
        if (i + 1 == n && m.role == "assistant" && m.content.empty() && m.reasoning.empty())
            break;
        net::ChatMessage cm;
        cm.role       = m.role;
        cm.content    = m.content;
        cm.name       = m.name;
        cm.toolCallId = m.toolCallId;
        // toolCalls in the chat::Message struct is a vector<ToolCall>; the API
        // expects a JSON array. For now, the chat view doesn't produce tool_calls,
        // so this field stays empty here. (The agent loop builds tool_calls directly.)
        out.push_back(cm);
    }
    return out;
}

} // namespace dione::app