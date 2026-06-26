#include "net/openrouter.h"

#include <nlohmann/json.hpp>

namespace dione::net {

using nlohmann::json;

bool ProviderPrefs::any() const
{
    return !order.empty() || allowFallbacks || requireParameters || dataCollection ||
           !only.empty() || !ignore.empty() || !quantizations.empty() || sort;
}

bool ReasoningPrefs::any() const
{
    return effort || maxTokens || exclude;
}

std::string BuildChatRequestBody(const RequestConfig& cfg,
                                 const std::vector<ChatMessage>& messages)
{
    json j;
    j["model"] = cfg.model;
    if (!cfg.models.empty()) j["models"] = cfg.models;
    if (cfg.route)           j["route"]  = *cfg.route;

    json arr = json::array();
    for (const auto& m : messages)
    {
        json jm;
        jm["role"]    = m.role;
        jm["content"] = m.content;
        if (!m.name.empty())        jm["name"]         = m.name;
        if (!m.toolCallId.empty())  jm["tool_call_id"] = m.toolCallId;
        if (!m.toolCalls.empty())
        {
            try { jm["tool_calls"] = json::parse(m.toolCalls); }
            catch (...) {}
        }
        arr.push_back(std::move(jm));
    }
    j["messages"] = std::move(arr);
    j["stream"]   = cfg.stream;

    if (cfg.temperature)       j["temperature"]        = *cfg.temperature;
    if (cfg.topP)              j["top_p"]               = *cfg.topP;
    if (cfg.topK)              j["top_k"]               = *cfg.topK;
    if (cfg.frequencyPenalty)  j["frequency_penalty"]   = *cfg.frequencyPenalty;
    if (cfg.presencePenalty)   j["presence_penalty"]    = *cfg.presencePenalty;
    if (cfg.repetitionPenalty) j["repetition_penalty"]  = *cfg.repetitionPenalty;
    if (cfg.minP)              j["min_p"]               = *cfg.minP;
    if (cfg.topA)              j["top_a"]               = *cfg.topA;
    if (cfg.maxTokens)         j["max_tokens"]          = *cfg.maxTokens;
    if (cfg.seed)              j["seed"]                = *cfg.seed;
    if (!cfg.stop.empty())     j["stop"]                = cfg.stop;

    if (cfg.responseFormat)    j["response_format"]     = json{ { "type", *cfg.responseFormat } };
    if (cfg.usageInclude)      j["usage"]               = json{ { "include", *cfg.usageInclude } };
    if (cfg.logprobs)          j["logprobs"]            = *cfg.logprobs;
    if (cfg.topLogprobs)       j["top_logprobs"]        = *cfg.topLogprobs;

    if (cfg.provider.any())
    {
        const auto& p = cfg.provider;
        json jp;
        if (!p.order.empty())         jp["order"]              = p.order;
        if (p.allowFallbacks)         jp["allow_fallbacks"]    = *p.allowFallbacks;
        if (p.requireParameters)      jp["require_parameters"] = *p.requireParameters;
        if (p.dataCollection)         jp["data_collection"]    = *p.dataCollection;
        if (!p.only.empty())          jp["only"]               = p.only;
        if (!p.ignore.empty())        jp["ignore"]             = p.ignore;
        if (!p.quantizations.empty()) jp["quantizations"]      = p.quantizations;
        if (p.sort)                   jp["sort"]               = *p.sort;
        j["provider"] = std::move(jp);
    }

    if (cfg.reasoning.any())
    {
        const auto& r = cfg.reasoning;
        json jr;
        if (r.effort)    jr["effort"]     = *r.effort;
        if (r.maxTokens) jr["max_tokens"] = *r.maxTokens;
        if (r.exclude)   jr["exclude"]    = *r.exclude;
        j["reasoning"] = std::move(jr);
    }

    // Advanced: merge a user-supplied raw JSON object over the top.
    if (!cfg.extraJson.empty())
    {
        try
        {
            json extra = json::parse(cfg.extraJson);
            if (extra.is_object())
                j.update(extra);
        }
        catch (...) { /* ignore malformed advanced JSON */ }
    }

    return j.dump();
}

std::vector<HttpHeader> BuildHeaders(const std::string& apiKey, const RequestConfig& cfg)
{
    std::vector<HttpHeader> h;
    h.push_back({ "Authorization", "Bearer " + apiKey });
    h.push_back({ "Content-Type", "application/json" });
    if (!cfg.referer.empty()) h.push_back({ "HTTP-Referer", cfg.referer });
    if (!cfg.title.empty())   h.push_back({ "X-Title", cfg.title });
    return h;
}

ChatResult ParseChatResponse(const std::string& body, long status)
{
    ChatResult r;
    r.status = status;
    try
    {
        json j = json::parse(body);
        if (j.contains("error"))
        {
            const auto& e = j["error"];
            r.error = e.is_object() ? e.value("message", "API error") : e.dump();
            return r;
        }
        if (j.contains("choices") && j["choices"].is_array() && !j["choices"].empty())
        {
            const auto& choice = j["choices"][0];
            if (choice.contains("message") && choice["message"].contains("content") &&
                choice["message"]["content"].is_string())
                r.content = choice["message"]["content"].get<std::string>();
        }
    }
    catch (const std::exception& e)
    {
        r.error = std::string("parse error: ") + e.what();
        return r;
    }
    if (r.content.empty() && r.error.empty() && (status < 200 || status >= 300))
        r.error = "HTTP " + std::to_string(status) + ": " + body.substr(0, 300);
    return r;
}

StreamDelta ParseStreamChunk(const std::string& payload)
{
    StreamDelta d;
    if (payload == "[DONE]") { d.done = true; return d; }
    try
    {
        json j = json::parse(payload);
        if (j.contains("choices") && j["choices"].is_array() && !j["choices"].empty())
        {
            const auto& c = j["choices"][0];
            if (c.contains("delta"))
            {
                const auto& dl = c["delta"];
                if (dl.contains("content") && dl["content"].is_string())
                    d.content = dl["content"].get<std::string>();
                if (dl.contains("reasoning") && dl["reasoning"].is_string())
                    d.reasoning = dl["reasoning"].get<std::string>();
            }
            if (c.contains("finish_reason") && c["finish_reason"].is_string())
                d.finishReason = c["finish_reason"].get<std::string>();
        }
    }
    catch (...) { /* partial/garbage chunk — ignore */ }
    return d;
}

void SseParser::Feed(const char* data, size_t len,
                     const std::function<void(const std::string&)>& onData)
{
    buf_.append(data, len);
    while (rd_ < buf_.size())
    {
        size_t pos = buf_.find('\n', rd_);
        if (pos == std::string::npos) break;
        std::string_view line(buf_.data() + rd_, pos - rd_);
        rd_ = pos + 1;

        std::string l(line);
        if (!l.empty() && l.back() == '\r') l.pop_back();

        if (l.size() >= 5 && l.compare(0, 5, "data:") == 0)
        {
            std::string payload = l.substr(5);
            size_t s = payload.find_first_not_of(' ');
            if (s == std::string::npos) { payload.clear(); }
            else if (s > 0) { payload.erase(0, s); }
            if (!payload.empty())
                onData(payload);
        }
    }

    if (rd_ > 65536)
    {
        buf_.erase(0, rd_);
        rd_ = 0;
    }
}

void SseParser::Reset()
{
    buf_.clear();
    rd_ = 0;
}

ModelsResult ParseModels(const std::string& body)
{
    ModelsResult r;
    try
    {
        json j = json::parse(body);
        if (j.contains("error"))
        {
            const auto& e = j["error"];
            r.error = e.is_object() ? e.value("message", "error") : e.dump();
            return r;
        }
        if (j.contains("data") && j["data"].is_array())
        {
            for (const auto& m : j["data"])
            {
                ModelInfo mi;
                mi.id   = m.value("id", std::string());
                mi.name = m.value("name", mi.id);
                if (m.contains("context_length") && m["context_length"].is_number())
                    mi.contextLength = m["context_length"].get<long>();
                if (m.contains("pricing") && m["pricing"].is_object())
                {
                    mi.promptPrice     = m["pricing"].value("prompt", std::string());
                    mi.completionPrice = m["pricing"].value("completion", std::string());
                }
                if (!mi.id.empty())
                    r.models.push_back(std::move(mi));
            }
        }
    }
    catch (const std::exception& e)
    {
        r.error = e.what();
    }
    return r;
}

CreditsResult ParseCredits(const std::string& body)
{
    CreditsResult r;
    try
    {
        json j = json::parse(body);
        if (j.contains("error"))
        {
            const auto& e = j["error"];
            r.error = e.is_object() ? e.value("message", "error") : e.dump();
            return r;
        }
        if (j.contains("data") && j["data"].is_object())
        {
            const auto& d = j["data"];
            if (d.contains("total_credits"))   // GET /credits
            {
                r.total   = d.value("total_credits", 0.0);
                r.usage   = d.value("total_usage", 0.0);
                r.hasData = true;
            }
            else                               // GET /auth/key
            {
                r.usage = d.value("usage", 0.0);
                if (d.contains("limit") && d["limit"].is_number())
                    r.total = d.value("limit", 0.0);
                r.label   = d.value("label", std::string());
                r.hasData = true;
            }
        }
    }
    catch (const std::exception& e)
    {
        r.error = e.what();
    }
    return r;
}

} // namespace dione::net
