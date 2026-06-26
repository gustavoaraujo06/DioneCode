#include "core/worker.h"

#include "net/http_client.h"

#include <cstring>

namespace dione::core {

namespace {

// Returns the number of bytes at the end of `s` that form an incomplete UTF-8
// multi-byte sequence (0 if the string ends on a complete character). Used to
// buffer split characters across SSE chunk boundaries so the UI never sees an
// invalid UTF-8 string mid-stream.
size_t TrailingIncompleteUtf8(const std::string& s)
{
    if (s.empty()) return 0;
    size_t n = s.size();
    // Scan backwards up to 4 bytes (max UTF-8 sequence length) to find the lead byte.
    size_t start = (n >= 4) ? n - 4 : 0;
    // Find the last lead byte (not a continuation byte 10xxxxxx)
    size_t leadPos = n; // invalid
    for (size_t i = n; i > start; --i)
    {
        unsigned char c = (unsigned char)s[i - 1];
        if ((c & 0xC0) != 0x80) { leadPos = i - 1; break; }
    }
    if (leadPos == n) return 0; // no lead byte in range — orphan continuation bytes
    unsigned char lb = (unsigned char)s[leadPos];
    if (lb < 0x80) return 0; // ASCII lead byte — complete

    size_t expected;
    if      ((lb & 0xE0) == 0xC0) expected = 2;
    else if ((lb & 0xF0) == 0xE0) expected = 3;
    else if ((lb & 0xF8) == 0xF0) expected = 4;
    else return 0; // invalid lead byte

    size_t have = n - leadPos;
    return (have < expected) ? (expected - have) : 0;
}

} // namespace

Worker::Worker() = default;

Worker::~Worker()
{
    cancel_.store(true);
    JoinThread();
}

void Worker::JoinThread()
{
    if (thread_.joinable())
        thread_.join();
}

void Worker::StartChat(std::string apiKey, net::RequestConfig cfg,
                       std::vector<net::ChatMessage> messages)
{
    // Cancel and finish any previous request before starting a new one.
    cancel_.store(true);
    JoinThread();
    cancel_.store(false);

    {
        std::lock_guard<std::mutex> lock(mtx_);
        std::queue<StreamEvent> empty;
        std::swap(queue_, empty);
    }

    busy_.store(true);
    thread_ = std::thread(&Worker::RunChat, this, std::move(apiKey), std::move(cfg),
                          std::move(messages));
}

void Worker::Cancel()
{
    cancel_.store(true);
}

std::vector<StreamEvent> Worker::Poll()
{
    std::vector<StreamEvent> out;
    std::lock_guard<std::mutex> lock(mtx_);
    while (!queue_.empty())
    {
        out.push_back(std::move(queue_.front()));
        queue_.pop();
    }
    return out;
}

void Worker::Push(EventType type, std::string text)
{
    std::lock_guard<std::mutex> lock(mtx_);
    queue_.push(StreamEvent{ type, std::move(text) });
}

void Worker::RunChat(std::string apiKey, net::RequestConfig cfg,
                     std::vector<net::ChatMessage> messages)
{
    net::HttpClient http;
    const std::string url  = cfg.baseUrl + "/chat/completions";
    const std::string body = net::BuildChatRequestBody(cfg, messages);
    const auto headers     = net::BuildHeaders(apiKey, cfg);

    if (apiKey.empty())
    {
        Push(EventType::Error, "No API key set. Add one in Settings.");
        Push(EventType::Done, "");
        busy_.store(false);
        return;
    }

    if (cfg.stream)
    {
        net::SseParser parser;
        // Buffer for incomplete trailing UTF-8 bytes that span SSE event boundaries
        std::string utf8Pending;
        auto onChunk = [&](const char* data, size_t len) -> bool
        {
            parser.Feed(data, len, [&](const std::string& payload)
            {
                net::StreamDelta d = net::ParseStreamChunk(payload);
                if (d.done) return;
                if (!d.reasoning.empty()) Push(EventType::Reasoning, d.reasoning);
                if (!d.content.empty())
                {
                    // Buffer the content and emit only complete UTF-8 sequences
                    utf8Pending += d.content;
                    size_t incomplete = TrailingIncompleteUtf8(utf8Pending);
                    size_t emitLen = (incomplete < utf8Pending.size())
                                     ? utf8Pending.size() - incomplete : 0;
                    if (emitLen > 0)
                    {
                        Push(EventType::Token, utf8Pending.substr(0, emitLen));
                        utf8Pending.erase(0, emitLen);
                    }
                }
            });
            return !cancel_.load();
        };
        auto onCancel = [&]() -> bool { return cancel_.load(); };

        net::HttpResponse resp = http.PostStream(url, body, headers, onChunk, onCancel, 0);

        // Flush any remaining buffered bytes after the stream ends
        if (!utf8Pending.empty())
            Push(EventType::Token, utf8Pending);

        if (resp.error == "cancelled")
            Push(EventType::Status, "cancelled");
        else if (!resp.error.empty())
            Push(EventType::Error, resp.error);
        else if (resp.status < 200 || resp.status >= 300)
            Push(EventType::Error, "HTTP " + std::to_string(resp.status));
    }
    else
    {
        net::HttpResponse resp = http.Post(url, body, headers, cfg.timeoutSec);
        net::ChatResult cr = net::ParseChatResponse(resp.body, resp.status);
        if (!cr.error.empty())
            Push(EventType::Error, cr.error);
        else
            Push(EventType::Token, cr.content);
    }

    Push(EventType::Done, "");
    busy_.store(false);
}

} // namespace dione::core
