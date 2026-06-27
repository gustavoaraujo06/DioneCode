#include "app/app.h"

#include "core/secret_store.h"
#include "ui/widgets.h"
#include "ui/style.h"
#include "ui/theme.h"
#include "IconsFontAwesome6.h"
#include "imgui.h"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace dione::app {
namespace {

// An optional float: a checkbox enables the parameter; when on, a slider edits it.
bool OptFloat(const char* label, std::optional<float>& o, float lo, float hi,
              float dflt, const char* fmt)
{
    bool changed = false;
    bool on = o.has_value();
    if (ui::Checkbox(label, &on)) { if (on) o = dflt; else o.reset(); changed = true; }
    if (o)
    {
        ImGui::Indent(14.0f);
        char id[128]; std::snprintf(id, sizeof id, "##%s_v", label);
        float v = *o;
        if (ui::SliderFloat(id, &v, lo, hi, fmt)) { o = v; changed = true; }
        ImGui::Unindent(14.0f);
    }
    return changed;
}

bool OptInt(const char* label, std::optional<int>& o, int lo, int hi,
            int dflt, const char* fmt)
{
    bool changed = false;
    bool on = o.has_value();
    if (ui::Checkbox(label, &on)) { if (on) o = dflt; else o.reset(); changed = true; }
    if (o)
    {
        ImGui::Indent(14.0f);
        char id[128]; std::snprintf(id, sizeof id, "##%s_v", label);
        int v = *o;
        if (ui::SliderInt(id, &v, lo, hi, fmt)) { o = v; changed = true; }
        ImGui::Unindent(14.0f);
    }
    return changed;
}

// Tri-state optional bool: (default) / On / Off.
bool OptBoolCombo(const char* label, std::optional<bool>& o)
{
    static const char* items[] = { "(default)", "On", "Off" };
    int idx = !o ? 0 : (*o ? 1 : 2);
    if (ui::Combo(label, &idx, items, 3))
    {
        if (idx == 0) o.reset(); else o = (idx == 1);
        return true;
    }
    return false;
}

// Optional enum string with a leading "(default)" entry.
bool OptStringCombo(const char* label, std::optional<std::string>& o,
                    const std::vector<const char*>& values)
{
    std::vector<const char*> items;
    items.reserve(values.size() + 1);
    items.push_back("(default)");
    for (const char* v : values) items.push_back(v);

    int idx = 0;
    if (o)
        for (size_t i = 0; i < values.size(); ++i)
            if (*o == values[i]) { idx = (int)i + 1; break; }

    if (ui::Combo(label, &idx, items.data(), (int)items.size()))
    {
        if (idx == 0) o.reset(); else o = values[idx - 1];
        return true;
    }
    return false;
}

// Comma-separated text bound to a string vector. Edits `buf`; reparses `target`.
bool CsvField(const char* label, std::string& buf, std::vector<std::string>& target)
{
    ui::Caption(label);
    char id[128]; std::snprintf(id, sizeof id, "##%s", label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    if (!ImGui::InputText(id, &buf)) return false;

    target.clear();
    size_t start = 0;
    while (start <= buf.size())
    {
        size_t comma = buf.find(',', start);
        std::string tok = buf.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        size_t a = tok.find_first_not_of(" \t");
        size_t b = tok.find_last_not_of(" \t");
        if (a != std::string::npos) target.push_back(tok.substr(a, b - a + 1));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return true;
}

bool TextField(const char* label, std::string& value, const char* hint = nullptr)
{
    ui::Caption(label);
    char id[128]; std::snprintf(id, sizeof id, "##%s", label);
    ImGui::SetNextItemWidth(-FLT_MIN);
    return hint ? ImGui::InputTextWithHint(id, hint, &value) : ImGui::InputText(id, &value);
}

bool Contains(const std::string& hay, const std::string& needle)
{
    if (needle.empty()) return true;
    auto it = std::search(hay.begin(), hay.end(), needle.begin(), needle.end(),
        [](char a, char b) { return std::tolower((unsigned char)a) == std::tolower((unsigned char)b); });
    return it != hay.end();
}

} // namespace

void App::RenderSettings()
{
    auto& r = config_.request;
    bool dirty = false;

    ImGui::BeginChild("##settingsscroll", ImGui::GetContentRegionAvail(), false);

    // ---- Connection ----
    ui::BeginGroupBox("Connection", ImVec2(0, 0));
    {
        ui::Caption("OpenRouter API key");
        ImGui::SetNextItemWidth(-FLT_MIN);
        ImGui::InputTextWithHint("##key", "sk-or-...", &keyEditBuf_, ImGuiInputTextFlags_Password);
        if (ui::Button(ICON_FA_KEY "  Save key", ImVec2(150, 0)))
        {
            apiKey_ = core::SecureString(keyEditBuf_);
            keyStatus_ = core::SaveApiKey(apiKey_) ? "Saved (DPAPI-encrypted)" : "Save failed";
            FetchCredits();
        }
        ImGui::SameLine();
        if (ui::Button("Clear", ImVec2(90, 0)))
        {
            keyEditBuf_.clear();
            apiKey_ = core::SecureString();
            core::SaveApiKey(core::SecureString());
            keyStatus_ = "Cleared";
        }
        if (!keyStatus_.empty()) { ImGui::SameLine(); ImGui::TextDisabled("%s", keyStatus_.c_str()); }

        if (TextField("Base URL", r.baseUrl))    dirty = true;
        if (TextField("HTTP-Referer", r.referer)) dirty = true;
        if (TextField("X-Title", r.title))       dirty = true;
        int timeout = (int)r.timeoutSec;
        if (ui::SliderInt("Timeout", &timeout, 5, 600, "%ds")) { r.timeoutSec = timeout; dirty = true; }
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Model ----
    ui::BeginGroupBox("Model", ImVec2(0, 0));
    {
        if (TextField("Model id", r.model, "openai/gpt-4o-mini")) dirty = true;
        if (ui::Button(ICON_FA_ROTATE "  Fetch models", ImVec2(170, 0))) FetchModels();
        ImGui::SameLine();
        if (!modelsStatus_.empty()) ImGui::TextDisabled("%s", modelsStatus_.c_str());

        if (!models_.empty())
        {
            ImGui::SetNextItemWidth(-FLT_MIN);
            ImGui::InputTextWithHint("##modelfilter", "filter models...", &modelFilter_);
            ImGui::BeginChild("##modellist", ImVec2(0, 170), true);
            for (const auto& m : models_)
            {
                if (!Contains(m.id, modelFilter_) && !Contains(m.name, modelFilter_)) continue;
                bool sel = (m.id == r.model);
                if (ImGui::Selectable(m.id.c_str(), sel)) { r.model = m.id; dirty = true; }
                if (ImGui::IsItemHovered() && m.contextLength > 0)
                    ImGui::SetTooltip("%s\ncontext: %ld\nprompt $/tok: %s  completion $/tok: %s",
                                      m.name.c_str(), m.contextLength,
                                      m.promptPrice.c_str(), m.completionPrice.c_str());
            }
            ImGui::EndChild();
        }

        if (CsvField("Fallback models (comma-separated)", bufModels_, r.models)) dirty = true;
        if (OptStringCombo("Route", r.route, { "fallback" })) dirty = true;
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Sampling ----
    ui::BeginGroupBox("Sampling", ImVec2(0, 0));
    {
        dirty |= OptFloat("Temperature", r.temperature, 0.0f, 2.0f, 1.0f, "%.2f");
        dirty |= OptFloat("Top P", r.topP, 0.0f, 1.0f, 1.0f, "%.2f");
        dirty |= OptInt  ("Top K", r.topK, 0, 200, 40, "%d");
        dirty |= OptFloat("Frequency penalty", r.frequencyPenalty, -2.0f, 2.0f, 0.0f, "%.2f");
        dirty |= OptFloat("Presence penalty", r.presencePenalty, -2.0f, 2.0f, 0.0f, "%.2f");
        dirty |= OptFloat("Repetition penalty", r.repetitionPenalty, 0.0f, 2.0f, 1.0f, "%.2f");
        dirty |= OptFloat("Min P", r.minP, 0.0f, 1.0f, 0.0f, "%.2f");
        dirty |= OptFloat("Top A", r.topA, 0.0f, 1.0f, 0.0f, "%.2f");
        dirty |= OptInt  ("Max tokens", r.maxTokens, 1, 32000, 1024, "%d");
        dirty |= OptInt  ("Seed", r.seed, 0, 1000000, 0, "%d");
        if (CsvField("Stop sequences", bufStop_, r.stop)) dirty = true;
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Reasoning ----
    ui::BeginGroupBox("Reasoning", ImVec2(0, 0));
    {
        dirty |= OptStringCombo("Effort", r.reasoning.effort, { "low", "medium", "high" });
        dirty |= OptInt("Reasoning max tokens", r.reasoning.maxTokens, 1, 32000, 2048, "%d");
        dirty |= OptBoolCombo("Exclude reasoning from output", r.reasoning.exclude);
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Provider routing ----
    ui::BeginGroupBox("Provider routing", ImVec2(0, 0));
    {
        dirty |= OptStringCombo("Sort by", r.provider.sort, { "price", "throughput", "latency" });
        dirty |= OptBoolCombo("Allow fallbacks", r.provider.allowFallbacks);
        dirty |= OptBoolCombo("Require parameters", r.provider.requireParameters);
        dirty |= OptStringCombo("Data collection", r.provider.dataCollection, { "allow", "deny" });
        if (CsvField("Order", bufOrder_, r.provider.order)) dirty = true;
        if (CsvField("Only providers", bufOnly_, r.provider.only)) dirty = true;
        if (CsvField("Ignore providers", bufIgnore_, r.provider.ignore)) dirty = true;
        if (CsvField("Quantizations", bufQuant_, r.provider.quantizations)) dirty = true;
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Output ----
    ui::BeginGroupBox("Output", ImVec2(0, 0));
    {
        if (ui::Checkbox("Stream responses", &r.stream)) dirty = true;
        dirty |= OptStringCombo("Response format", r.responseFormat, { "text", "json_object" });
        dirty |= OptBoolCombo("Include usage accounting", r.usageInclude);
        dirty |= OptBoolCombo("Log probabilities", r.logprobs);
        dirty |= OptInt("Top logprobs", r.topLogprobs, 0, 20, 5, "%d");
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Advanced ----
    ui::BeginGroupBox("Advanced", ImVec2(0, 0));
    {
        ui::Caption("Extra JSON (merged verbatim into the request body)");
        if (ImGui::InputTextMultiline("##extra", &r.extraJson, ImVec2(-FLT_MIN, 80))) dirty = true;
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    // ---- Appearance ----
    ui::BeginGroupBox("Appearance", ImVec2(0, 0));
    {
        if (ui::ColorEdit("Accent color", config_.accent)) { ApplyAccentFromConfig(); ui::ApplyTheme(); dirty = true; }
    }
    ui::EndGroupBox();
    ImGui::Dummy(ImVec2(0, 8));

    ImGui::EndChild();

    if (dirty) MarkConfigDirty();
}

} // namespace dione::app
