#pragma once

// OpenRouter API helpers: build chat/completions request bodies + headers from a
// RequestConfig, and parse responses (full + streaming SSE), the /models catalog
// and /credits. Kept free of UI and threading so it can be unit-reasoned about.

#include "net/http_client.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace dione::net {

// ---- request shaping -------------------------------------------------------

struct ProviderPrefs
{
    std::vector<std::string>   order;             // preferred provider order
    std::optional<bool>        allowFallbacks;
    std::optional<bool>        requireParameters;
    std::optional<std::string> dataCollection;    // "allow" | "deny"
    std::vector<std::string>   only;              // whitelist providers
    std::vector<std::string>   ignore;            // blacklist providers
    std::vector<std::string>   quantizations;     // e.g. "fp8","int4"
    std::optional<std::string> sort;              // "price"|"throughput"|"latency"
    bool any() const;
};

struct ReasoningPrefs
{
    std::optional<std::string> effort;     // "low" | "medium" | "high"
    std::optional<int>         maxTokens;
    std::optional<bool>        exclude;     // hide reasoning from output
    bool any() const;
};

// Everything that shapes a chat request. The Settings view edits this directly;
// std::optional fields are omitted from the JSON when unset.
struct RequestConfig
{
    // connection
    std::string baseUrl = "https://openrouter.ai/api/v1";
    std::string referer = "https://github.com/dionecode/dionecode";
    std::string title   = "DioneCode";
    long        timeoutSec = 120;

    // model / routing
    std::string                model = "openai/gpt-4o-mini";
    std::vector<std::string>   models;   // fallback chain
    std::optional<std::string> route;    // e.g. "fallback"

    // sampling
    std::optional<float> temperature;
    std::optional<float> topP;
    std::optional<int>   topK;
    std::optional<float> frequencyPenalty;
    std::optional<float> presencePenalty;
    std::optional<float> repetitionPenalty;
    std::optional<float> minP;
    std::optional<float> topA;
    std::optional<int>   maxTokens;
    std::optional<int>   seed;
    std::vector<std::string> stop;

    // output
    bool                       stream = true;
    std::optional<std::string> responseFormat; // "text" | "json_object"
    std::optional<bool>        usageInclude;
    std::optional<bool>        logprobs;
    std::optional<int>         topLogprobs;

    ProviderPrefs  provider;
    ReasoningPrefs reasoning;

    // Advanced escape hatch: raw JSON object merged into the request body.
    std::string extraJson;
};

struct ChatMessage
{
    std::string role;     // "system" | "user" | "assistant" | "tool"
    std::string content;
    std::string name;     // optional (tool name for tool-role messages)
    std::string toolCallId;   // for tool-role messages
    std::string toolCalls;    // JSON array of tool_calls (assistant messages)
};

// Serialize the chat/completions request body (JSON).
std::string BuildChatRequestBody(const RequestConfig& cfg,
                                 const std::vector<ChatMessage>& messages);

// Authorization + OpenRouter attribution headers.
std::vector<HttpHeader> BuildHeaders(const std::string& apiKey, const RequestConfig& cfg);

// ---- response parsing ------------------------------------------------------

struct ChatResult
{
    long        status = 0;
    std::string content;   // assistant message content
    std::string error;     // non-empty on API/parse error
};
ChatResult ParseChatResponse(const std::string& body, long status);

// One delta extracted from a streaming chunk.
struct StreamDelta
{
    std::string content;       // incremental assistant text (may be empty)
    std::string reasoning;     // incremental reasoning text (may be empty)
    std::string finishReason;  // set on the final chunk
    bool        done = false;  // "[DONE]" sentinel seen
};
StreamDelta ParseStreamChunk(const std::string& payload);

// Incremental Server-Sent-Events splitter. Feed raw bytes; for each complete
// "data:" line it invokes onData(payload) with the payload (or "[DONE]").
class SseParser
{
public:
    void Feed(const char* data, size_t len,
              const std::function<void(const std::string&)>& onData);
    void Reset();
private:
    std::string buf_;
    size_t      rd_ = 0;  // read offset (avoids O(n) erase)
};

// ---- catalog / account -----------------------------------------------------

struct ModelInfo
{
    std::string id;
    std::string name;
    long        contextLength = 0;
    std::string promptPrice;       // USD per token (string as returned)
    std::string completionPrice;
};
struct ModelsResult
{
    std::vector<ModelInfo> models;
    std::string            error;
};
ModelsResult ParseModels(const std::string& body);

struct CreditsResult
{
    double      total = 0;     // total credits granted
    double      usage = 0;     // credits used
    bool        hasData = false;
    std::string label;
    std::string error;
};
CreditsResult ParseCredits(const std::string& body);

} // namespace dione::net
