#include "app/view_agent.h"

#include "agent/tools.h"
#include "ui/widgets.h"
#include "ui/style.h"
#include "IconsFontAwesome6.h"

#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <sstream>

namespace dione::app {

AgentView::AgentView()
{
    // Default workspace to a temp-like dir in the app's APPDATA
    char* env = nullptr;
    size_t len = 0;
    if (_dupenv_s(&env, &len, "USERPROFILE") == 0 && env)
    {
        workspaceRoot_ = std::string(env) + "\\DioneCode_Workspace";
        free(env);
    }
    ws_ = agent::Workspace(workspaceRoot_);
}

AgentView::~AgentView()
{
    StopAgent();
}

void AgentView::StopAgent()
{
    agentCancel_.store(true);
    // Release the permission gate if blocked, so the agent thread can exit
    gate_.CancelPending();
    if (agentThread_.joinable())
        agentThread_.join();
    agentCancel_.store(false);
    agentRunning_.store(false);
}

void AgentView::DrainEvents()
{
    std::vector<agent::AgentEvent> batch;
    {
        std::lock_guard<std::mutex> lock(agentMtx_);
        std::swap(batch, pendingEvents_);
    }
    for (const auto& ev : batch)
    {
        eventLog_.push_back(ev);
        if (eventLog_.size() > 500)
            eventLog_.erase(eventLog_.begin());
    }
    // Check for completion
    for (const auto& ev : batch)
    {
        if (ev.type == agent::AgentEventType::Done ||
            ev.type == agent::AgentEventType::Error)
            agentRunning_.store(false);
    }
}

void AgentView::Render(bool apiKeySet, const net::RequestConfig& requestCfg,
                       const std::string& apiKey)
{
    cachedApiKey_    = apiKey;
    cachedRequestCfg_ = requestCfg;

    if (ImGui::BeginChild("##agentscroll", ImGui::GetContentRegionAvail(), false))
    {
        RenderConfig();
        ImGui::Dummy(ImVec2(0, 8));

        // --- user input + Run ---
        ui::BeginGroupBox("Instruction", ImVec2(0, 0));
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextMultiline("##agentinput", &agentInput_,
                                      ImVec2(-FLT_MIN, 90),
                                      ImGuiInputTextFlags_CtrlEnterForNewLine);

            if (agentRunning_.load())
            {
                if (ui::Button(ICON_FA_STOP "  Stop", ImVec2(120, 0)))
                    StopAgent();
            }
            else
            {
                if (ui::Button(ICON_FA_PLAY "  Run Agent", ImVec2(160, 0)))
                    SendAgentMessage();
            }
            ImGui::SameLine();
            ImGui::TextDisabled("Sends instruction to agent with full tool access");
        }
        ui::EndGroupBox();
        ImGui::Dummy(ImVec2(0, 8));

        // --- tool log ---
        ui::BeginGroupBox("Tool Log", ImVec2(0, ImGui::GetContentRegionAvail().y));
        {
            if (eventLog_.empty())
                ImGui::TextDisabled("Run an agent instruction to see tool execution here.");
            else
            {
                ImGui::BeginChild("##toollogscroll", ImGui::GetContentRegionAvail(), false,
                                  ImGuiWindowFlags_AlwaysVerticalScrollbar);
                for (size_t i = 0; i < eventLog_.size(); ++i)
                {
                    const auto& ev = eventLog_[i];
                    switch (ev.type)
                    {
                    case agent::AgentEventType::ToolCallStarted:
                        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::Accent()));
                        ImGui::TextWrapped(ICON_FA_WRENCH "  %s", ev.toolName.c_str());
                        ImGui::PopStyleColor();
                        ImGui::SameLine();
                        ImGui::TextDisabled("  %s", ev.text.c_str());
                        break;

                    case agent::AgentEventType::ToolCallResult:
                        ImGui::PushStyleColor(ImGuiCol_Text, ui::U32(ui::col::TextDim));
                        ImGui::TextWrapped("  -> %s", ev.text.c_str());
                        ImGui::PopStyleColor();
                        break;

                    case agent::AgentEventType::Token:
                        ImGui::TextUnformatted(ev.text.c_str());
                        break;

                    case agent::AgentEventType::Error:
                        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0xE8, 0x11, 0x23, 0xFF));
                        ImGui::TextWrapped("Error: %s", ev.text.c_str());
                        ImGui::PopStyleColor();
                        break;

                    default:
                        break;
                    }
                }
                ImGui::SetScrollHereY(1.0f);
                ImGui::EndChild();
            }
        }
        ui::EndGroupBox();
    }
    ImGui::EndChild();
}

void AgentView::RenderConfig()
{
    ui::BeginGroupBox("Agent Configuration", ImVec2(0, 0));
    {
        ui::Caption("Workspace root");
        ImGui::SetNextItemWidth(-FLT_MIN);
        if (ImGui::InputTextWithHint("##wspath", workspaceRoot_.c_str(), &workspaceRoot_,
                                      ImGuiInputTextFlags_EnterReturnsTrue))
        {
            ws_ = agent::Workspace(workspaceRoot_);
        }

        ui::Caption("System prompt");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextMultiline("##sysprompt", &systemPrompt_,
                                  ImVec2(-FLT_MIN, 60));

        if (ui::SliderInt("Max iterations", &maxIterations_, 1, 50, "%d"))
            maxIterations_ = std::max(1, std::min(50, maxIterations_));

        // Permission mode
        static const char* modes[] = { "Ask always", "Auto-approve reads", "Full auto" };
        int modeIdx = (int)gate_.mode();
        if (ui::Combo("Permission mode", &modeIdx, modes, 3))
            gate_.SetMode(static_cast<agent::PermissionMode>(modeIdx));

        // Enabled tools checkboxes
        ImGui::TextUnformatted("Enabled tools:");
        const auto& tools = agent::AllTools();
        int mask = enabledToolsMask_;
        for (size_t i = 0; i < tools.size(); ++i)
        {
            bool on = (mask & (1 << (int)i)) != 0;
            if (ui::Checkbox(tools[i].name.c_str(), &on))
            {
                if (on) mask |= (1 << (int)i);
                else    mask &= ~(1 << (int)i);
                enabledToolsMask_ = mask;
            }
        }
    }
    ui::EndGroupBox();
}

void AgentView::SendAgentMessage()
{
    if (agentInput_.empty() || agentRunning_.load()) return;

    StopAgent();  // ensure clean slate

    agentRunning_.store(true);
    eventLog_.clear();

    agent::AgentConfig cfg;
    cfg.apiKey        = cachedApiKey_;
    cfg.requestCfg    = cachedRequestCfg_;
    cfg.model         = cachedRequestCfg_.model;
    cfg.workspaceRoot = workspaceRoot_;
    cfg.systemPrompt  = systemPrompt_;
    cfg.maxIterations = maxIterations_;

    std::vector<net::ChatMessage> messages;
    messages.push_back({ "user", agentInput_, "", "", "" });

    // Capture only values, not `this` members that could race.
    // Events go through the mutex-guarded queue; cancellation via atomic.
    agentThread_ = std::thread([this, cfg, messages]()
    {
        agent::RunAgentLoop(cfg, messages, gate_,
            [this](const agent::AgentEvent& ev)
            {
                {
                    std::lock_guard<std::mutex> lock(agentMtx_);
                    pendingEvents_.push_back(ev);
                }
                if (ev.type == agent::AgentEventType::Done ||
                    ev.type == agent::AgentEventType::Error)
                    agentRunning_.store(false);
            },
            agentCancel_);
    });

    agentInput_.clear();
}

} // namespace dione::app
