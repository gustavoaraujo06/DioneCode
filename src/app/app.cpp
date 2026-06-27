#include "app/app.h"

#include "core/paths.h"
#include "core/secret_store.h"
#include "net/http_client.h"
#include "platform/dx11_app.h"
#include "ui/widgets.h"
#include "ui/style.h"
#include "ui/fonts.h"
#include "ui/theme.h"
#include "IconsFontAwesome6.h"
#include "imgui.h" // IMGUI_DEFINE_MATH_OPERATORS is set project-wide
#include "misc/cpp/imgui_stdlib.h"

#include <chrono>
#include <cstdlib>

namespace dione::app {
namespace {

constexpr float kRainbow  = 2.0f;            // top accent strip
constexpr float kTitleBar = 34.0f;           // title-bar height below the strip
constexpr float kTopBand  = kRainbow + kTitleBar;
constexpr float kBtnW     = 46.0f;           // window-control button width

// A scrolling rainbow strip (same spirit as the kit's window header).
void DrawRainbow(ImDrawList* dl, ImVec2 p0, ImVec2 p1)
{
    const int N = 48;
    float t = (float)ImGui::GetTime() * 0.12f;
    float w = p1.x - p0.x;
    if (w <= 0) return;
    float seg = w / N;
    for (int i = 0; i < N; ++i)
    {
        float x0 = p0.x + seg * i;
        float x1 = (i == N - 1) ? p1.x : x0 + seg;
        ImU32 c0 = ui::U32(ui::RainbowHue(t, -(float)i / N));
        ImU32 c1 = ui::U32(ui::RainbowHue(t, -(float)(i + 1) / N));
        dl->AddRectFilledMultiColor(ImVec2(x0, p0.y), ImVec2(x1, p1.y), c0, c1, c1, c0);
    }
}

// One title-bar window control. Returns true on click.
bool WindowButton(const char* id, const char* icon, bool danger)
{
    ImVec2 sz(kBtnW, kTitleBar);
    ImVec2 p0 = ImGui::GetCursorScreenPos();
    bool clicked = ImGui::InvisibleButton(id, sz);
    bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (hovered)
        dl->AddRectFilled(p0, p0 + sz,
                          danger ? IM_COL32(0xE8, 0x11, 0x23, 0xFF) : ui::U32(ui::col::FrameHover));

    ImU32 fg = ui::U32(hovered ? (danger ? ImVec4(1, 1, 1, 1) : ui::col::TextBright)
                               : ui::col::TextDim);
    ImVec2 ts = ImGui::CalcTextSize(icon);
    dl->AddText(p0 + (sz - ts) * 0.5f, fg, icon);
    return clicked;
}

} // namespace

App::App()
{
    config_ = core::Load();
    apiKey_ = core::LoadApiKey();
    keyEditBuf_ = apiKey_.str();

    // Fall back to the environment if no key has been stored yet.
    if (apiKey_.empty())
    {
        char*  env = nullptr;
        size_t len = 0;
        if (_dupenv_s(&env, &len, "OPENROUTER_API_KEY") == 0 && env)
        {
            keyEditBuf_ = std::string(env);
            apiKey_ = core::SecureString(keyEditBuf_);
            free(env);
        }
    }

    ApplyAccentFromConfig();
    SyncSettingsBuffers();

    // Switching/creating a conversation must abandon any in-flight request so its
    // tokens can't bleed into (or overwrite) the newly selected conversation.
    chatView_.SetOnSwitch([this]
    {
        streaming_ = false;
        worker_.Interrupt();
    });
}

void App::Render()
{
    PumpWorker();
    PollAsync();
    FlushConfigIfDue();
    agentView_.DrainEvents();

    const ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(vp->Pos);
    ImGui::SetNextWindowSize(vp->Size);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::col::WindowBg);

    ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
    ImGui::Begin("##root", nullptr, flags);

    RenderTitleBar();

    // Body: rail + content, with a little breathing room.
    ImGui::SetCursorPos(ImVec2(0, kTopBand));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 10));
    ImGui::BeginChild("##body", ImGui::GetContentRegionAvail(), false);
    {
        RenderRail();
        ImGui::SameLine();
        ImGui::BeginChild("##content", ImGui::GetContentRegionAvail(), false);
        switch (view_)
        {
        case View::Chat:
        {
            std::vector<net::ChatMessage> dummyMsgs;
            auto sendCb = [this](std::vector<net::ChatMessage> msgs)
            {
                StartChatSend();
            };
            chatView_.Render(config_.request.model,
                             !apiKey_.empty(),
                             credits_,
                             streaming_,
                             config_.request,
                             worker_,
                             dummyMsgs,
                             status_,
                             sendCb);
        }
        break;
        case View::Settings: RenderSettings(); break;
        case View::Agent:    RenderAgent();    break;
        }
        ImGui::EndChild();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar();

    RenderApprovalModal();

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void App::RenderTitleBar()
{
    float W = ImGui::GetWindowWidth();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImVec2 org = ImGui::GetWindowPos();

    // Rainbow strip + title-bar background.
    DrawRainbow(dl, org, org + ImVec2(W, kRainbow));
    dl->AddRectFilled(org + ImVec2(0, kRainbow), org + ImVec2(W, kTopBand), ui::U32(ui::col::WindowBg));

    // App title (bold).
    ImGui::PushFont(ui::Fonts::Bold, ui::Fonts::BaseSize);
    const char* title = "DioneCode";
    float th = ImGui::GetFontSize();
    dl->AddText(org + ImVec2(14, kRainbow + (kTitleBar - th) * 0.5f),
                ui::U32(ui::col::TextBright), title);
    ImGui::PopFont();

    // Window controls (right-aligned): minimize, maximize/restore, close.
    ImGui::SetCursorPos(ImVec2(W - kBtnW * 3.0f, kRainbow));
    if (WindowButton("##min", ICON_FA_WINDOW_MINIMIZE, false)) host::Minimize();
    ImGui::SameLine(0, 0);
    if (WindowButton("##max", host::IsWindowMaximized() ? ICON_FA_WINDOW_RESTORE : ICON_FA_WINDOW_MAXIMIZE, false))
        host::ToggleMaximize();
    ImGui::SameLine(0, 0);
    if (WindowButton("##close", ICON_FA_XMARK, true)) host::Close();

    // Tell the host the caption band height and which part is interactive (the
    // buttons), so dragging works everywhere except over the controls.
    host::SetTitleBarHeight(kTopBand);
    host::SetCaptionExclusion(W - kBtnW * 3.0f, 0.0f, W, kTopBand);
}

void App::RenderRail()
{
    struct RailItem { const char* icon; View view; };
    static const RailItem rail[] = {
        { ICON_FA_COMMENT, View::Chat },
        { ICON_FA_GEAR,    View::Settings },
        { ICON_FA_ROBOT,   View::Agent },
    };

    ui::BeginTabRail();
    for (const auto& item : rail)
        if (ui::TabRailButton(item.icon, view_ == item.view))
            view_ = item.view;
    ui::EndTabRail();
}

// ---- approval modal (shown regardless of active view) ----------------------

void App::RenderApprovalModal()
{
    if (agentView_.Gate().HasPending())
        ImGui::OpenPopup("Tool Approval##DioneCode");

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Tool Approval##DioneCode", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize))
    {
        auto req = agentView_.Gate().PendingRequest();

        ImGui::PushFont(ui::Fonts::Bold);
        ImGui::TextUnformatted(req.toolName.c_str());
        ImGui::PopFont();

        if (!req.description.empty())
            ImGui::TextWrapped("%s", req.description.c_str());

        if (!req.detail.empty())
        {
            ImGui::Separator();
            ImGui::BeginChild("##detail", ImVec2(600, 300), true);
            ImGui::PushFont(ui::Fonts::Mono);
            ImGui::TextUnformatted(req.detail.c_str());
            ImGui::PopFont();
            ImGui::EndChild();
        }

        ImGui::Separator();

        if (ImGui::Button("Approve", ImVec2(120, 0)))
        {
            agentView_.Gate().Respond({ true, false });
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Approve All", ImVec2(120, 0)))
        {
            agentView_.Gate().SetRememberFor(req.toolName, req.destructive);
            agentView_.Gate().Respond({ true, true });
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Deny", ImVec2(120, 0)))
        {
            agentView_.Gate().Respond({ false, false });
            ImGui::CloseCurrentPopup();
        }

        ImGui::EndPopup();
    }
}

// ---- worker pump -----------------------------------------------------------

void App::PumpWorker()
{
    const uint64_t cur = worker_.Epoch();
    for (const auto& ev : worker_.Poll())
    {
        if (ev.epoch != cur)
            continue; // event from a superseded run — drop it
        switch (ev.type)
        {
        case core::EventType::Token:
            chatView_.AppendToken(ev.text);
            break;
        case core::EventType::Reasoning:
            chatView_.AppendReasoning(ev.text);
            break;
        case core::EventType::Status:
            status_ = ev.text;
            break;
        case core::EventType::Error:
            status_ = "Error: " + ev.text;
            streaming_ = false;
            break;
        case core::EventType::Done:
            streaming_ = false;
            chatView_.OnStreamDone();
            break;
        }
    }
}

void App::StartChatSend()
{
    if (streaming_) return;
    status_.clear();

    auto outgoing = chatView_.GetOutgoingMessages();
    if (outgoing.empty()) return;

    net::RequestConfig req = config_.request;
    req.stream = true;
    streaming_ = true;
    worker_.StartChat(std::string(apiKey_.data(), apiKey_.size()),
                      std::move(req), std::move(outgoing));
}

void App::RenderAgent()
{
    agentView_.Render(!apiKey_.empty(), config_.request,
                      std::string(apiKey_.data(), apiKey_.size()));
}

// ---- settings / persistence plumbing --------------------------------------

void App::MarkConfigDirty()
{
    configDirty_ = true;
    lastChangeT_ = ImGui::GetTime();
}

void App::FlushConfigIfDue()
{
    // Debounce: write at most ~once edits settle, so dragging a slider doesn't
    // hammer the disk every frame.
    if (configDirty_ && ImGui::GetTime() - lastChangeT_ > 0.6)
    {
        core::Save(config_);
        configDirty_ = false;
    }
}

void App::ApplyAccentFromConfig()
{
    ui::SetAccent(ImVec4(config_.accent[0], config_.accent[1], config_.accent[2], 1.0f));
}

namespace {
std::string Join(const std::vector<std::string>& v)
{
    std::string s;
    for (size_t i = 0; i < v.size(); ++i) { if (i) s += ", "; s += v[i]; }
    return s;
}
} // namespace

void App::SyncSettingsBuffers()
{
    const auto& r = config_.request;
    bufStop_   = Join(r.stop);
    bufModels_ = Join(r.models);
    bufOrder_  = Join(r.provider.order);
    bufOnly_   = Join(r.provider.only);
    bufIgnore_ = Join(r.provider.ignore);
    bufQuant_  = Join(r.provider.quantizations);
}

void App::PollAsync()
{
    using namespace std::chrono_literals;
    if (modelsFuture_.valid() &&
        modelsFuture_.wait_for(0s) == std::future_status::ready)
    {
        net::ModelsResult res = modelsFuture_.get();
        if (!res.error.empty())
            modelsStatus_ = "Models error: " + res.error;
        else
        {
            models_ = std::move(res.models);
            modelsStatus_ = std::to_string(models_.size()) + " models";
        }
    }
    if (creditsFuture_.valid() &&
        creditsFuture_.wait_for(0s) == std::future_status::ready)
    {
        credits_ = creditsFuture_.get();
    }
}

void App::FetchModels()
{
    modelsStatus_ = "Loading models...";
    std::string url = config_.request.baseUrl + "/models";
    std::string key(apiKey_.data(), apiKey_.size());
    modelsFuture_ = std::async(std::launch::async, [url, key]() -> net::ModelsResult
    {
        net::HttpClient http;
        std::vector<net::HttpHeader> headers;
        if (!key.empty()) headers.push_back({ "Authorization", "Bearer " + key });
        net::HttpResponse resp = http.Get(url, headers, 30);
        if (!resp.error.empty())
        {
            net::ModelsResult r; r.error = resp.error; return r;
        }
        return net::ParseModels(resp.body);
    });
}

void App::FetchCredits()
{
    if (apiKey_.empty()) return;
    std::string url = config_.request.baseUrl + "/credits";
    std::string key(apiKey_.data(), apiKey_.size());
    creditsFuture_ = std::async(std::launch::async, [url, key]() -> net::CreditsResult
    {
        net::HttpClient http;
        std::vector<net::HttpHeader> headers{ { "Authorization", "Bearer " + key } };
        net::HttpResponse resp = http.Get(url, headers, 30);
        if (!resp.error.empty())
        {
            net::CreditsResult r; r.error = resp.error; return r;
        }
        return net::ParseCredits(resp.body);
    });
}

} // namespace dione::app