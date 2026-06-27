#include "app/view_agent.h"

#include "agent/tools.h"
#include "core/paths.h"
#include "platform/file_dialog.h"
#include "ui/widgets.h"
#include "ui/style.h"
#include "ui/fonts.h"
#include "IconsFontAwesome6.h"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <ctime>

namespace dione::app {
namespace fs = std::filesystem;
using nlohmann::json;

namespace {

constexpr float kCardW       = 150.0f;
constexpr float kCardH       = 112.0f;
constexpr float kCardSpacing = 12.0f;

const char* const kPermissionModes[] = { "Ask always", "Auto-approve reads", "Full auto" };

std::string NowIso()
{
    auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm gmt{};
    gmtime_s(&gmt, &t);
    char buf[32];
    std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &gmt);
    return buf;
}

// Tool names enabled by a bitmask over AllTools(), in declaration order.
std::vector<std::string> EnabledToolNames(int mask)
{
    std::vector<std::string> out;
    const auto& tools = agent::AllTools();
    for (size_t i = 0; i < tools.size(); ++i)
        if (mask & (1 << static_cast<int>(i)))
            out.push_back(tools[i].name);
    return out;
}

// A square workspace/add card drawn by hand. Returns true on left-click.
bool DrawCard(const char* id, const char* icon, const std::string& label, bool accentIcon)
{
    ImVec2 p0   = ImGui::GetCursorScreenPos();
    ImVec2 size(kCardW, kCardH);

    bool pressed = ImGui::InvisibleButton(id, size);
    bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 p1(p0.x + size.x, p0.y + size.y);
    dl->AddRectFilled(p0, p1, ui::U32(hovered ? ui::col::FrameHover : ui::col::GroupBg),
                      ui::metric::GroupRounding);
    dl->AddRect(p0, p1, ui::U32(hovered ? ui::Accent() : ui::col::BorderInner),
                ui::metric::GroupRounding, 0, 1.0f);

    ImFont* f = ui::Fonts::Default;

    const float iconSz = 40.0f;
    ImVec2 is = f->CalcTextSizeA(iconSz, FLT_MAX, 0.0f, icon);
    dl->AddText(f, iconSz, ImVec2(p0.x + (size.x - is.x) * 0.5f, p0.y + 24.0f),
                ui::U32(accentIcon ? ui::Accent() : ui::col::TextBright), icon);

    const float lblSz = ui::Fonts::BaseSize;
    float wrapW = size.x - 12.0f;
    ImVec2 ls = f->CalcTextSizeA(lblSz, wrapW, wrapW, label.c_str());
    float lw = ls.x < wrapW ? ls.x : wrapW;
    dl->PushClipRect(p0, p1, true);
    dl->AddText(f, lblSz, ImVec2(p0.x + (size.x - lw) * 0.5f, p0.y + size.y - 38.0f),
                ui::U32(hovered ? ui::col::TextBright : ui::col::Text),
                label.c_str(), nullptr, wrapW);
    dl->PopClipRect();
    return pressed;
}

void HeaderTitle(const char* text, float scale = 1.3f)
{
    ImGui::PushFont(ui::Fonts::Bold, ui::Fonts::BaseSize * scale);
    ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextBright));
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

} // namespace

// ===========================================================================

AgentView::AgentView()
{
    workspaces_ = agent::LoadWorkspaces();
    std::sort(workspaces_.begin(), workspaces_.end(),
              [](const agent::WorkspaceEntry& a, const agent::WorkspaceEntry& b)
              { return a.lastOpened > b.lastOpened; });
    conv_ = chat::NewConversation();
}

AgentView::~AgentView()
{
    StopAgent();
}

void AgentView::Render(bool apiKeySet, const net::RequestConfig& requestCfg,
                       const std::string& apiKey)
{
    apiKeySet_        = apiKeySet;
    cachedApiKey_     = apiKey;
    cachedRequestCfg_ = requestCfg;

    switch (screen_)
    {
    case Screen::Workspaces:    RenderWorkspaceGrid();    break;
    case Screen::Conversations: RenderConversationList(); break;
    case Screen::Chat:          RenderChatScreen();       break;
    }
}

// ---- workspaces ------------------------------------------------------------

void AgentView::RenderWorkspaceGrid()
{
    HeaderTitle("Workspaces");
    ImGui::TextDisabled("Open a workspace to resume its conversations, or add a new folder.");
    ImGui::Dummy(ImVec2(0, 10));

    float availX = ImGui::GetContentRegionAvail().x;
    int cols = static_cast<int>((availX + kCardSpacing) / (kCardW + kCardSpacing));
    if (cols < 1) cols = 1;

    int removeIdx = -1;
    const int total = static_cast<int>(workspaces_.size());

    for (int i = 0; i < total; ++i)
    {
        if (i % cols != 0) ImGui::SameLine(0, kCardSpacing);
        ImGui::PushID(i);
        std::string name = agent::WorkspaceName(workspaces_[i].path);
        if (DrawCard("##wscard", ICON_FA_FOLDER, name, false))
            OpenWorkspace(i);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("%s", workspaces_[i].path.c_str());
        if (ImGui::BeginPopupContextItem("##wsctx"))
        {
            if (ImGui::MenuItem("Remove from list")) removeIdx = i;
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }

    // "Add workspace" card always last.
    if (total % cols != 0) ImGui::SameLine(0, kCardSpacing);
    ImGui::PushID("add");
    if (DrawCard("##addcard", ICON_FA_PLUS, "Add workspace", true))
        AddWorkspaceFromPicker();
    ImGui::PopID();

    if (removeIdx >= 0) RemoveWorkspace(removeIdx);
}

void AgentView::AddWorkspaceFromPicker()
{
    std::optional<std::string> picked = host::PickFolder("Select a workspace folder");
    if (!picked || picked->empty()) return;

    for (int i = 0; i < static_cast<int>(workspaces_.size()); ++i)
        if (workspaces_[i].path == *picked) { OpenWorkspace(i); return; }

    agent::WorkspaceEntry w;
    w.path       = *picked;
    w.lastOpened = NowIso();
    workspaces_.push_back(std::move(w));
    PersistWorkspaces();
    OpenWorkspace(static_cast<int>(workspaces_.size()) - 1);
}

void AgentView::OpenWorkspace(int index)
{
    if (index < 0 || index >= static_cast<int>(workspaces_.size())) return;
    StopAgent();
    activeWs_ = index;
    workspaces_[index].lastOpened = NowIso();
    PersistWorkspaces();

    // Apply this workspace's permission mode.
    gate_.SetMode(static_cast<agent::PermissionMode>(workspaces_[index].permissionMode));

    NewConversation();
    RefreshConversations();
    screen_ = Screen::Conversations;
}

void AgentView::RemoveWorkspace(int index)
{
    if (index < 0 || index >= static_cast<int>(workspaces_.size())) return;
    if (index == activeWs_)      activeWs_ = -1;
    else if (index < activeWs_)  --activeWs_;
    workspaces_.erase(workspaces_.begin() + index);
    PersistWorkspaces();
}

void AgentView::PersistWorkspaces()
{
    agent::SaveWorkspaces(workspaces_);
}

agent::WorkspaceEntry* AgentView::ActiveWorkspace()
{
    if (activeWs_ < 0 || activeWs_ >= static_cast<int>(workspaces_.size())) return nullptr;
    return &workspaces_[activeWs_];
}

// ---- conversations ---------------------------------------------------------

void AgentView::RefreshConversations()
{
    convFiles_.clear();
    agent::WorkspaceEntry* ws = ActiveWorkspace();
    if (!ws) return;
    for (const auto& p : chat::ListConversations(core::WorkspaceConversationsDir(ws->path)))
    {
        chat::Conversation c = chat::LoadConversation(p);
        ConvEntry e;
        e.path  = p;
        e.title = c.title.empty() ? p.stem().string() : c.title;
        convFiles_.push_back(std::move(e));
    }
}

void AgentView::RenderConversationList()
{
    agent::WorkspaceEntry* ws = ActiveWorkspace();
    if (!ws) { screen_ = Screen::Workspaces; return; }

    if (ui::Button(ICON_FA_ARROW_LEFT, ImVec2(40, 0)))
    {
        StopAgent();
        activeWs_ = -1;
        screen_ = Screen::Workspaces;
        return;
    }
    ImGui::SameLine();
    HeaderTitle(agent::WorkspaceName(ws->path).c_str());
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ws->path.c_str());

    ImGui::Dummy(ImVec2(0, 8));
    if (ui::Button(ICON_FA_PLUS "  New conversation", ImVec2(210, 0)))
    {
        NewConversation();
        screen_ = Screen::Chat;
        return;
    }
    ImGui::Dummy(ImVec2(0, 6));

    ui::BeginGroupBox("Conversations", ImVec2(0, ImGui::GetContentRegionAvail().y));
    {
        if (convFiles_.empty())
            ImGui::TextDisabled("No conversations yet. Start a new one above.");

        int deleteIdx = -1;
        for (int i = 0; i < static_cast<int>(convFiles_.size()); ++i)
        {
            const ConvEntry& e = convFiles_[i];
            ImGui::PushID(i);
            if (renamingConv_ == e.path)
            {
                ImGui::SetNextItemWidth(-FLT_MIN);
                if (ImGui::InputText("##rename", &renameBuf_,
                                     ImGuiInputTextFlags_EnterReturnsTrue))
                {
                    chat::RenameConversation(e.path, renameBuf_);
                    renamingConv_.clear();
                    RefreshConversations();
                    ImGui::PopID();
                    break;
                }
                if (!ImGui::IsItemActive() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                    renamingConv_.clear();
            }
            else
            {
                std::string label = e.title.empty() ? std::string("(untitled)") : e.title;
                if (ImGui::Selectable(label.c_str()))
                {
                    LoadConversationFile(e.path);
                    screen_ = Screen::Chat;
                    ImGui::PopID();
                    break;
                }
                if (ImGui::BeginPopupContextItem("##cctx"))
                {
                    if (ImGui::MenuItem("Rename"))
                    {
                        renamingConv_ = e.path;
                        renameBuf_    = e.title;
                    }
                    if (ImGui::MenuItem("Delete")) deleteIdx = i;
                    ImGui::EndPopup();
                }
            }
            ImGui::PopID();
        }

        if (deleteIdx >= 0)
        {
            chat::DeleteConversation(convFiles_[deleteIdx].path);
            RefreshConversations();
        }
    }
    ui::EndGroupBox();
}

void AgentView::NewConversation()
{
    StopAgent();
    conv_ = chat::NewConversation();
    currentConvFile_.clear();
    mdCache_.clear();
    input_.clear();
    scrollToBottom_ = true;
}

void AgentView::LoadConversationFile(const fs::path& path)
{
    chat::Conversation loaded = chat::LoadConversation(path);
    if (loaded.id.empty()) return;
    StopAgent();
    conv_            = std::move(loaded);
    currentConvFile_ = path;
    mdCache_.clear();
    input_.clear();
    scrollToBottom_ = true;
}

void AgentView::SaveCurrentConversation()
{
    agent::WorkspaceEntry* ws = ActiveWorkspace();
    if (!ws) return;

    if (conv_.title == "New conversation" && !conv_.messages.empty())
        conv_.title = chat::DeriveTitle(conv_);
    conv_.modifiedAt = std::chrono::system_clock::now();

    fs::path dir = core::WorkspaceConversationsDir(ws->path);
    if (currentConvFile_.empty())
    {
        // Unique stem: slug + conversation id, so same-titled chats never collide.
        std::string stem = chat::Slugify(conv_.title) + "-" + conv_.id;
        fs::path p = dir / (stem + ".json");
        if (chat::SaveConversation(conv_, p))
            currentConvFile_ = p;
    }
    else
    {
        chat::SaveConversation(conv_, currentConvFile_);
    }
}

// ---- chat screen -----------------------------------------------------------

void AgentView::RenderChatScreen()
{
    agent::WorkspaceEntry* ws = ActiveWorkspace();
    if (!ws) { screen_ = Screen::Workspaces; return; }

    // Header: back + workspace/title, gear settings on the right.
    if (ui::Button(ICON_FA_ARROW_LEFT, ImVec2(40, 0)))
    {
        StopAgent();
        RefreshConversations();
        screen_ = Screen::Conversations;
        return;
    }
    ImGui::SameLine();
    HeaderTitle(agent::WorkspaceName(ws->path).c_str(), 1.15f);
    ImGui::SameLine();
    ImGui::TextDisabled("/ %s", conv_.title.c_str());

    const float gearW = 120.0f;
    ImGui::SameLine();
    float target = ImGui::GetContentRegionMax().x - gearW;
    if (target > ImGui::GetCursorPosX()) ImGui::SetCursorPosX(target);
    if (ui::Button(ICON_FA_GEAR "  Settings", ImVec2(gearW, 0)))
        ImGui::OpenPopup("##agentsettings");
    RenderSettingsPopup(*ws);

    if (!apiKeySet_)
    {
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0xE0, 0xA0, 0x20, 0xFF));
        ImGui::TextWrapped(ICON_FA_ROBOT "  No API key set - add one in Settings " ICON_FA_GEAR);
        ImGui::PopStyleColor();
    }

    ImGui::Separator();

    // Reserve room for the composer below the transcript.
    const float composerH = 64.0f
                          + ImGui::GetFrameHeightWithSpacing()
                          + ImGui::GetStyle().ItemSpacing.y * 3.0f
                          + 12.0f;
    float splitH = ImGui::GetContentRegionAvail().y - composerH;
    if (splitH < 80.0f) splitH = 80.0f;

    ImGui::BeginChild("##agentchatpane", ImVec2(0, splitH), false);
    RenderTranscript();
    ImGui::EndChild();

    ImGui::Separator();
    RenderComposer();
}

void AgentView::RenderSettingsPopup(agent::WorkspaceEntry& ws)
{
    if (!ImGui::BeginPopup("##agentsettings")) return;

    ImGui::PushFont(ui::Fonts::Bold);
    ImGui::TextUnformatted("Agent settings");
    ImGui::PopFont();
    ImGui::Separator();

    bool dirty = false;

    int modeIdx = static_cast<int>(gate_.mode());
    if (ui::Combo("Permission mode", &modeIdx, kPermissionModes, 3))
    {
        gate_.SetMode(static_cast<agent::PermissionMode>(modeIdx));
        ws.permissionMode = modeIdx;
        dirty = true;
    }

    ui::Caption("System prompt");
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextMultiline("##sysprompt", &ws.systemPrompt, ImVec2(380, 80));
    if (ImGui::IsItemDeactivatedAfterEdit()) dirty = true;

    if (ui::SliderInt("Max iterations", &ws.maxIterations, 1, 50, "%d"))
        ws.maxIterations = std::max(1, std::min(50, ws.maxIterations));
    if (ImGui::IsItemDeactivatedAfterEdit()) dirty = true;

    ImGui::Dummy(ImVec2(0, 4));
    ImGui::TextUnformatted("Enabled tools:");
    const auto& tools = agent::AllTools();
    int mask = ws.enabledToolsMask;
    for (size_t i = 0; i < tools.size(); ++i)
    {
        bool on = (mask & (1 << static_cast<int>(i))) != 0;
        if (ui::Checkbox(tools[i].name.c_str(), &on))
        {
            if (on) mask |= (1 << static_cast<int>(i));
            else    mask &= ~(1 << static_cast<int>(i));
            ws.enabledToolsMask = mask;
            dirty = true;
        }
    }

    if (dirty) PersistWorkspaces();
    ImGui::EndPopup();
}

void AgentView::RenderTranscript()
{
    float availH = ImGui::GetContentRegionAvail().y;
    ImGui::BeginChild("##agenttranscript", ImVec2(0, availH), false,
                      ImGuiWindowFlags_AlwaysVerticalScrollbar);

    ImGui::Dummy(ImVec2(0, 4));

    for (size_t i = 0; i < conv_.messages.size(); ++i)
    {
        const auto& m = conv_.messages[i];
        if (m.role == "system" || m.role == "tool") continue;
        bool user = (m.role == "user");

        ImGui::PushID(static_cast<int>(i));

        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(user ? ui::Accent() : ui::col::TextDim));
        ImGui::PushFont(ui::Fonts::Bold);
        ImGui::TextUnformatted(user ? "You" : "Assistant");
        ImGui::PopFont();
        ImGui::PopStyleColor();
        ImGui::Dummy(ImVec2(0, 2));

        bool isLast = (i + 1 == conv_.messages.size());
        bool thinking = (m.role == "assistant" && m.content.empty() &&
                         m.toolCalls.empty() && agentRunning_.load() && isLast);
        if (thinking)
        {
            ImGui::TextDisabled(ICON_FA_ROBOT "  thinking...");
        }
        else if (!m.content.empty())
        {
            if (i >= mdCache_.size()) mdCache_.resize(i + 1);
            auto& cache = mdCache_[i];
            if (cache.contentLen != m.content.size() || cache.blocks.empty())
            {
                cache.blocks = chat::ParseMarkdown(m.content);
                cache.contentLen = m.content.size();
            }
            chat::RenderMarkdown(cache.blocks);
        }

        for (int k = 0; k < static_cast<int>(m.toolCalls.size()); ++k)
            RenderToolCallCard(m.toolCalls[k], k);

        if (!m.reasoning.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
            if (ImGui::TreeNodeEx("##reasoning", ImGuiTreeNodeFlags_SpanAvailWidth, "Reasoning"))
            {
                ImGui::PushTextWrapPos();
                ImGui::TextUnformatted(m.reasoning.c_str());
                ImGui::PopTextWrapPos();
                ImGui::TreePop();
            }
            ImGui::PopStyleColor();
        }

        ImGui::Dummy(ImVec2(0, 10));
        ImGui::PopID();
    }

    if (scrollToBottom_)
    {
        ImGui::SetScrollHereY(1.0f);
        scrollToBottom_ = false;
    }
    ImGui::EndChild();
}

void AgentView::RenderToolCallCard(const chat::ToolCall& tc, int idx)
{
    ImGui::PushID(idx);

    ImVec4 statusCol = (tc.status == "error")   ? ImVec4(0.91f, 0.18f, 0.18f, 1.0f)
                     : (tc.status == "running") ? ui::Accent()
                                                : ui::col::TextDim;

    ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(statusCol));
    bool open = ImGui::TreeNodeEx("##tc", ImGuiTreeNodeFlags_SpanAvailWidth,
                                  ICON_FA_WRENCH "  %s", tc.name.c_str());
    ImGui::PopStyleColor();

    if (open)
    {
        if (!tc.arguments.empty())
        {
            ImGui::PushFont(ui::Fonts::Mono);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
            ImGui::TextWrapped("%s", tc.arguments.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        if (!tc.result.empty())
        {
            std::string r = tc.result;
            if (r.size() > 4000) { r.erase(4000); r += "\n... (truncated)"; }
            ImGui::PushFont(ui::Fonts::Mono);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::Text));
            ImGui::TextWrapped("%s", r.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
        else if (tc.status == "running")
        {
            ImGui::TextDisabled("running...");
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void AgentView::RenderComposer()
{
    bool running = agentRunning_.load();

    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputTextMultiline("##agentcompose", &input_, ImVec2(-FLT_MIN, 64.0f),
                              ImGuiInputTextFlags_CtrlEnterForNewLine |
                              ImGuiInputTextFlags_AllowTabInput);

    if (!running &&
        ImGui::Shortcut(ImGuiKey_Enter, ImGuiInputFlags_RouteAlways) &&
        ImGui::IsItemFocused() &&
        !input_.empty())
    {
        HandleComposerInput();
    }

    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 4);

    if (running)
    {
        if (ui::Button(ICON_FA_STOP "  Stop", ImVec2(120, 0)))
        {
            StopAgent();
            FinalizeTurn();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("Agent is working...");
    }
    else
    {
        if (ui::Button(ICON_FA_PAPER_PLANE "  Send", ImVec2(120, 0)))
            HandleComposerInput();
        ImGui::SameLine();
        ImGui::TextDisabled("Enter to send, Ctrl+Enter for new line");
    }
}

// ---- agent turn ------------------------------------------------------------

bool AgentView::HandleComposerInput()
{
    if (agentRunning_.load()) return false;

    size_t end = input_.find_last_not_of(" \t\r\n");
    if (end == std::string::npos) { input_.clear(); return false; }
    input_.erase(end + 1);
    if (input_.empty()) return false;

    chat::Message userMsg;
    userMsg.role    = "user";
    userMsg.content = input_;
    conv_.messages.push_back(userMsg);
    conv_.modifiedAt = std::chrono::system_clock::now();

    chat::Message asst;
    asst.role = "assistant";
    conv_.messages.push_back(asst);

    mdCache_.resize(conv_.messages.size());
    input_.clear();
    scrollToBottom_ = true;

    if (conv_.title == "New conversation")
        conv_.title = chat::DeriveTitle(conv_);

    SendAgentMessage();
    return true;
}

std::vector<net::ChatMessage> AgentView::BuildApiMessages() const
{
    std::vector<net::ChatMessage> out;
    int callCounter = 0;
    const size_t n = conv_.messages.size();

    for (size_t i = 0; i < n; ++i)
    {
        const auto& m = conv_.messages[i];

        // Skip a trailing empty assistant placeholder (the in-progress turn).
        if (i + 1 == n && m.role == "assistant" && m.content.empty() &&
            m.reasoning.empty() && m.toolCalls.empty())
            break;

        if (m.role == "assistant" && !m.toolCalls.empty())
        {
            json arr = json::array();
            std::vector<std::string> ids;
            for (const auto& tc : m.toolCalls)
            {
                std::string id = "call_" + std::to_string(callCounter++);
                ids.push_back(id);
                json jt;
                jt["id"]                   = id;
                jt["type"]                 = "function";
                jt["function"]["name"]     = tc.name;
                jt["function"]["arguments"] = tc.arguments.empty() ? "{}" : tc.arguments;
                arr.push_back(std::move(jt));
            }
            net::ChatMessage am;
            am.role      = "assistant";
            am.content   = m.content;
            am.toolCalls = arr.dump();
            out.push_back(std::move(am));

            for (size_t k = 0; k < m.toolCalls.size(); ++k)
            {
                net::ChatMessage tm;
                tm.role       = "tool";
                tm.content    = m.toolCalls[k].result;
                tm.toolCallId = ids[k];
                out.push_back(std::move(tm));
            }
        }
        else
        {
            net::ChatMessage cm;
            cm.role       = m.role;
            cm.content    = m.content;
            cm.name       = m.name;
            cm.toolCallId = m.toolCallId;
            out.push_back(std::move(cm));
        }
    }
    return out;
}

void AgentView::SendAgentMessage()
{
    agent::WorkspaceEntry* ws = ActiveWorkspace();
    if (!ws) return;
    if (agentRunning_.load()) return;

    StopAgent(); // join any prior thread, clear stale events

    agent::AgentConfig cfg;
    cfg.apiKey        = cachedApiKey_;
    cfg.requestCfg    = cachedRequestCfg_;
    cfg.model         = cachedRequestCfg_.model;
    cfg.workspaceRoot = ws->path;
    cfg.systemPrompt  = ws->systemPrompt;
    cfg.maxIterations = ws->maxIterations;
    cfg.enabledTools  = EnabledToolNames(ws->enabledToolsMask);

    gate_.SetMode(static_cast<agent::PermissionMode>(ws->permissionMode));

    std::vector<net::ChatMessage> messages = BuildApiMessages();

    agentCancel_.store(false);
    agentFinished_.store(false);
    agentRunning_.store(true);

    agentThread_ = std::thread([this, cfg, messages]()
    {
        agent::RunAgentLoop(cfg, messages, gate_,
            [this](const agent::AgentEvent& ev)
            {
                std::lock_guard<std::mutex> lock(agentMtx_);
                pendingEvents_.push_back(ev);
            },
            agentCancel_);
        agentFinished_.store(true);
    });
}

void AgentView::StopAgent()
{
    agentCancel_.store(true);
    gate_.CancelPending();
    if (agentThread_.joinable())
        agentThread_.join();
    agentCancel_.store(false);
    agentFinished_.store(false);
    agentRunning_.store(false);

    std::lock_guard<std::mutex> lock(agentMtx_);
    pendingEvents_.clear();
}

void AgentView::FinalizeTurn()
{
    // Any tool calls still "running" were interrupted.
    for (auto& m : conv_.messages)
        for (auto& tc : m.toolCalls)
            if (tc.status == "running") tc.status = "error";

    // Drop a trailing empty assistant placeholder.
    if (!conv_.messages.empty())
    {
        const auto& b = conv_.messages.back();
        if (b.role == "assistant" && b.content.empty() && b.reasoning.empty() &&
            b.toolCalls.empty())
        {
            conv_.messages.pop_back();
            if (mdCache_.size() > conv_.messages.size())
                mdCache_.resize(conv_.messages.size());
        }
    }

    SaveCurrentConversation();
    RefreshConversations();
}

// ---- event draining (UI thread) --------------------------------------------

void AgentView::DrainEvents()
{
    std::vector<agent::AgentEvent> batch;
    {
        std::lock_guard<std::mutex> lock(agentMtx_);
        std::swap(batch, pendingEvents_);
    }

    auto ensureAssistant = [&]() -> chat::Message& {
        if (conv_.messages.empty() || conv_.messages.back().role != "assistant")
        {
            chat::Message m; m.role = "assistant";
            conv_.messages.push_back(std::move(m));
            mdCache_.resize(conv_.messages.size());
        }
        return conv_.messages.back();
    };

    bool touched = false;

    for (const auto& ev : batch)
    {
        switch (ev.type)
        {
        case agent::AgentEventType::Token:
        {
            chat::Message* a = &ensureAssistant();
            // If the current assistant message already executed tool calls, the
            // model is producing a fresh textual turn — start a new message so the
            // tool cards stay grouped with their preceding text.
            if (!a->toolCalls.empty())
            {
                chat::Message m; m.role = "assistant";
                conv_.messages.push_back(std::move(m));
                mdCache_.resize(conv_.messages.size());
                a = &conv_.messages.back();
            }
            a->content += ev.text;
            size_t idx = conv_.messages.size() - 1;
            if (idx < mdCache_.size()) mdCache_[idx].contentLen = 0;
            touched = true;
            break;
        }
        case agent::AgentEventType::Reasoning:
            ensureAssistant().reasoning += ev.text;
            touched = true;
            break;

        case agent::AgentEventType::ToolCallStarted:
        {
            chat::Message& a = ensureAssistant();
            chat::ToolCall tc;
            tc.name = ev.toolName;
            // The event text is "<toolName> <args>"; keep just the args.
            std::string args = ev.text;
            std::string prefix = ev.toolName + " ";
            if (args.rfind(prefix, 0) == 0) args.erase(0, prefix.size());
            tc.arguments = args;
            tc.status = "running";
            a.toolCalls.push_back(std::move(tc));
            touched = true;
            break;
        }
        case agent::AgentEventType::ToolCallResult:
        {
            // Attach to the most recent running tool call.
            for (auto it = conv_.messages.rbegin(); it != conv_.messages.rend(); ++it)
            {
                bool found = false;
                for (auto tcIt = it->toolCalls.rbegin(); tcIt != it->toolCalls.rend(); ++tcIt)
                {
                    if (tcIt->status == "running")
                    {
                        tcIt->result = ev.text;
                        tcIt->status = "done";
                        found = true;
                        break;
                    }
                }
                if (found) break;
            }
            touched = true;
            break;
        }
        case agent::AgentEventType::Error:
        {
            chat::Message& a = ensureAssistant();
            if (!a.content.empty()) a.content += "\n\n";
            a.content += "**Error:** " + ev.text;
            size_t idx = conv_.messages.size() - 1;
            if (idx < mdCache_.size()) mdCache_[idx].contentLen = 0;
            touched = true;
            break;
        }
        default:
            break;
        }
    }

    if (touched) scrollToBottom_ = true;

    // The worker thread sets agentFinished_ when RunAgentLoop returns (covers all
    // exit paths: done, error, cancel, max-iterations).
    if (agentFinished_.load() && agentRunning_.load())
    {
        if (agentThread_.joinable()) agentThread_.join();
        agentFinished_.store(false);
        agentRunning_.store(false);
        FinalizeTurn();
    }
}

} // namespace dione::app
