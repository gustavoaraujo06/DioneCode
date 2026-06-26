// DioneCode — entry point.
// An agentic OpenRouter coding assistant built on the dione UI kit
// (Win32 + Direct3D11 + Dear ImGui host). RunApp drives App::Render once per frame.

#include "platform/dx11_app.h"
#include "net/http_client.h"
#include "net/openrouter.h"
#include "app/app.h"

#include <cstdio>
#include <cstring>

// Headless diagnostic: hit OpenRouter's keyless /models endpoint to verify the
// full HTTP + TLS + JSON stack end-to-end. Run: DioneCode.exe --selftest-net
static int SelfTestNet()
{
    dione::net::HttpClient http;
    auto resp = http.Get("https://openrouter.ai/api/v1/models", {}, 30);
    auto models = dione::net::ParseModels(resp.body);
    std::printf("net selftest: status=%ld error='%s' models=%zu\n",
                resp.status, resp.error.c_str(), models.models.size());
    if (!models.models.empty())
        std::printf("  first model: %s\n", models.models.front().id.c_str());
    return (resp.ok() && models.error.empty() && !models.models.empty()) ? 0 : 2;
}

int main(int argc, char** argv)
{
    dione::net::GlobalInit();

    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--selftest-net") == 0)
        {
            int rc = SelfTestNet();
            dione::net::GlobalCleanup();
            return rc;
        }
    }

    // App is constructed inside a block so its destructor (which joins the
    // agent worker thread) runs BEFORE curl global cleanup.
    int rc = 0;
    {
        dione::app::App app;
        rc = dione::RunApp(L"DioneCode", 1280, 800, [&]
        {
            app.Render();
        });
    }

    dione::net::GlobalCleanup();
    return rc;
}
