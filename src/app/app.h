#pragma once

// DioneCode — top-level application object. Owns all UI/app state and is driven
// once per frame by dione::RunApp's render callback (see main.cpp). The window is
// a single dione panel with a left icon tab-rail switching between the Chat,
// Settings and Agent views.

#include "app/view_chat.h"
#include "app/view_agent.h"
#include "core/config.h"
#include "core/secret_store.h"
#include "core/worker.h"
#include "net/openrouter.h"

#include <future>
#include <string>
#include <vector>

namespace dione::app {

enum class View
{
    Chat = 0,
    Settings,
    Agent,
};

class App
{
public:
    App();

    // Draw the whole application for the current frame.
    void Render();

private:
    void RenderTitleBar();  // custom borderless title bar (rainbow + controls)
    void RenderRail();      // left FontAwesome tab-rail
    void RenderSettings();  // Settings view (Phase 2, in view_settings.cpp)
    void RenderAgent();     // Agent / workspace view (Phase 4)
    void RenderApprovalModal(); // permission-gate modal (shown regardless of view)

    void PumpWorker();          // drain worker events into the transcript each frame
    void StartChatSend();       // called when ChatView wants to send

    // settings/persistence helpers
    void MarkConfigDirty();     // schedule a debounced save
    void FlushConfigIfDue();    // write settings.json once edits settle
    void ApplyAccentFromConfig();
    void SyncSettingsBuffers();  // config vectors -> CSV text buffers
    void PollAsync();            // resolve models/credits futures
    void FetchModels();
    void FetchCredits();

    View view_ = View::Chat;

    // ---- configuration + secrets ----
    core::AppConfig config_;
    core::SecureString apiKey_;     // held in memory; persisted via DPAPI secret_store
    std::string     keyEditBuf_;    // plaintext buffer for Settings UI editing only
    std::string     keyStatus_;
    bool            configDirty_ = false;
    double          lastChangeT_ = 0.0;

    // ---- model catalog + account ----
    std::future<net::ModelsResult>  modelsFuture_;
    std::vector<net::ModelInfo>     models_;
    std::string                     modelsStatus_;
    std::string                     modelFilter_;
    std::future<net::CreditsResult> creditsFuture_;
    net::CreditsResult              credits_;

    // ---- settings list-field text buffers (CSV-edited) ----
    std::string bufStop_, bufModels_, bufOrder_, bufOnly_, bufIgnore_, bufQuant_;

    // ---- chat state (Phase 3: ChatView + worker) ----
    ChatView          chatView_;
    AgentView         agentView_;
    core::Worker      worker_;
    std::string       status_;      // last status/error line
    bool              streaming_ = false;
};

} // namespace dione::app