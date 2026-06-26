#include "core/config.h"
#include "core/paths.h"

#include <nlohmann/json.hpp>

#include <fstream>

namespace dione::core {

using nlohmann::json;

namespace {

template <class T>
void PutOpt(json& j, const char* key, const std::optional<T>& o)
{
    if (o) j[key] = *o;
}

void GetOptF(const json& j, const char* k, std::optional<float>& o)
{
    if (j.contains(k) && j[k].is_number()) o = j[k].get<float>();
}
void GetOptI(const json& j, const char* k, std::optional<int>& o)
{
    if (j.contains(k) && j[k].is_number()) o = j[k].get<int>();
}
void GetOptB(const json& j, const char* k, std::optional<bool>& o)
{
    if (j.contains(k) && j[k].is_boolean()) o = j[k].get<bool>();
}
void GetOptS(const json& j, const char* k, std::optional<std::string>& o)
{
    if (j.contains(k) && j[k].is_string()) o = j[k].get<std::string>();
}
void GetVecS(const json& j, const char* k, std::vector<std::string>& v)
{
    if (j.contains(k) && j[k].is_array()) v = j[k].get<std::vector<std::string>>();
}

json ProviderToJson(const net::ProviderPrefs& p)
{
    json j;
    if (!p.order.empty())         j["order"]              = p.order;
    PutOpt(j, "allow_fallbacks",  p.allowFallbacks);
    PutOpt(j, "require_parameters", p.requireParameters);
    PutOpt(j, "data_collection",  p.dataCollection);
    if (!p.only.empty())          j["only"]               = p.only;
    if (!p.ignore.empty())        j["ignore"]             = p.ignore;
    if (!p.quantizations.empty()) j["quantizations"]      = p.quantizations;
    PutOpt(j, "sort",             p.sort);
    return j;
}

void ProviderFromJson(const json& j, net::ProviderPrefs& p)
{
    GetVecS(j, "order", p.order);
    GetOptB(j, "allow_fallbacks", p.allowFallbacks);
    GetOptB(j, "require_parameters", p.requireParameters);
    GetOptS(j, "data_collection", p.dataCollection);
    GetVecS(j, "only", p.only);
    GetVecS(j, "ignore", p.ignore);
    GetVecS(j, "quantizations", p.quantizations);
    GetOptS(j, "sort", p.sort);
}

} // namespace

bool Save(const AppConfig& cfg)
{
    const auto& r = cfg.request;
    json j;

    j["baseUrl"]    = r.baseUrl;
    j["referer"]    = r.referer;
    j["title"]      = r.title;
    j["timeoutSec"] = r.timeoutSec;

    j["model"] = r.model;
    if (!r.models.empty()) j["models"] = r.models;
    PutOpt(j, "route", r.route);

    PutOpt(j, "temperature",        r.temperature);
    PutOpt(j, "top_p",              r.topP);
    PutOpt(j, "top_k",              r.topK);
    PutOpt(j, "frequency_penalty",  r.frequencyPenalty);
    PutOpt(j, "presence_penalty",   r.presencePenalty);
    PutOpt(j, "repetition_penalty", r.repetitionPenalty);
    PutOpt(j, "min_p",              r.minP);
    PutOpt(j, "top_a",              r.topA);
    PutOpt(j, "max_tokens",         r.maxTokens);
    PutOpt(j, "seed",               r.seed);
    if (!r.stop.empty()) j["stop"] = r.stop;

    j["stream"] = r.stream;
    PutOpt(j, "response_format", r.responseFormat);
    PutOpt(j, "usage_include",   r.usageInclude);
    PutOpt(j, "logprobs",        r.logprobs);
    PutOpt(j, "top_logprobs",    r.topLogprobs);

    if (r.provider.any())  j["provider"]  = ProviderToJson(r.provider);
    if (r.reasoning.any())
    {
        json jr;
        PutOpt(jr, "effort",     r.reasoning.effort);
        PutOpt(jr, "max_tokens", r.reasoning.maxTokens);
        PutOpt(jr, "exclude",    r.reasoning.exclude);
        j["reasoning"] = jr;
    }
    if (!r.extraJson.empty()) j["extra_json"] = r.extraJson;

    j["accent"] = { cfg.accent[0], cfg.accent[1], cfg.accent[2], cfg.accent[3] };

    std::ofstream f(SettingsPath(), std::ios::trunc);
    if (!f) return false;
    f << j.dump(2);
    return static_cast<bool>(f);
}

AppConfig Load()
{
    AppConfig cfg;
    std::ifstream f(SettingsPath());
    if (!f) return cfg;

    json j;
    try { f >> j; }
    catch (...) { return cfg; }
    if (!j.is_object()) return cfg;

    auto& r = cfg.request;
    if (j.contains("baseUrl"))    r.baseUrl    = j.value("baseUrl", r.baseUrl);
    if (j.contains("referer"))    r.referer    = j.value("referer", r.referer);
    if (j.contains("title"))      r.title      = j.value("title", r.title);
    if (j.contains("timeoutSec")) r.timeoutSec = j.value("timeoutSec", r.timeoutSec);

    if (j.contains("model")) r.model = j.value("model", r.model);
    GetVecS(j, "models", r.models);
    GetOptS(j, "route", r.route);

    GetOptF(j, "temperature",        r.temperature);
    GetOptF(j, "top_p",              r.topP);
    GetOptI(j, "top_k",              r.topK);
    GetOptF(j, "frequency_penalty",  r.frequencyPenalty);
    GetOptF(j, "presence_penalty",   r.presencePenalty);
    GetOptF(j, "repetition_penalty", r.repetitionPenalty);
    GetOptF(j, "min_p",              r.minP);
    GetOptF(j, "top_a",              r.topA);
    GetOptI(j, "max_tokens",         r.maxTokens);
    GetOptI(j, "seed",               r.seed);
    GetVecS(j, "stop", r.stop);

    if (j.contains("stream")) r.stream = j.value("stream", r.stream);
    GetOptS(j, "response_format", r.responseFormat);
    GetOptB(j, "usage_include",   r.usageInclude);
    GetOptB(j, "logprobs",        r.logprobs);
    GetOptI(j, "top_logprobs",    r.topLogprobs);

    if (j.contains("provider") && j["provider"].is_object())
        ProviderFromJson(j["provider"], r.provider);
    if (j.contains("reasoning") && j["reasoning"].is_object())
    {
        const auto& jr = j["reasoning"];
        GetOptS(jr, "effort",     r.reasoning.effort);
        GetOptI(jr, "max_tokens", r.reasoning.maxTokens);
        GetOptB(jr, "exclude",    r.reasoning.exclude);
    }
    if (j.contains("extra_json")) r.extraJson = j.value("extra_json", std::string());

    if (j.contains("accent") && j["accent"].is_array() && j["accent"].size() == 4)
        for (int i = 0; i < 4; ++i)
            if (j["accent"][i].is_number()) cfg.accent[i] = j["accent"][i].get<float>();

    return cfg;
}

} // namespace dione::core
