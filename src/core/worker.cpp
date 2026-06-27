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
    // Supersede + cancel so every run aborts, then join them all. Blocking here is
    // fine (teardown), and joining guarantees no thread touches us after we die.
    epoch_.fetch_add(1);
    cancel_.store(true);
    if (run_.thread.joinable())
        run_.thread.join();
    for (auto& r : retired_)
        if (r.thread.joinable())
            r.thread.join();
}

void Worker::ReapFinishedRuns()
{
    for (auto it = retired_.begin(); it != retired_.end();)
    {
        if (it->done && it->done->load())
        {
            if (it->thread.joinable())
                it->thread.join(); // already returned — join is immediate
            it = retired_.erase(it);
        }
        else
            ++it;
    }
}

void Worker::StartChat(std::string apiKey, net::RequestConfig cfg,
                       std::vector<net::ChatMessage> messages)
{
    // A fresh run id supersedes any in-flight run, which sees the epoch change in
    // its onChunk/onCancel and aborts promptly. The UI thread never blocks here.
    const uint64_t myEpoch = epoch_.fetch_add(1) + 1;
    cancel_.store(false); // Stop applies to the run we're about to start

    // Retire the previous run: join it if it already finished, otherwise park it
    // for lazy reaping so we never wait on a still-running request.
    if (run_.thread.joinable())
    {
        if (run_.done && run_.done->load())
            run_.thread.join();
        else
            retired_.push_back(std::move(run_));
    }
    run_ = Run{};
    ReapFinishedRuns();

    {
        std::lock_guard<std::mutex> lock(mtx_);
        std::queue<StreamEvent> empty;
        std::swap(queue_, empty);
    }

    busy_.store(true);
    run_.done   = std::make_shared<std::atomic<bool>>(false);
    run_.thread = std::thread(&Worker::RunChat, this, myEpoch, run_.done,
                              std::move(apiKey), std::move(cfg), std::move(messages));
}

void Worker::Cancel()
{
    cancel_.store(true);
}

void Worker::Interrupt()
{
    // Abandon the in-flight run without waiting: bump the epoch so its remaining
    // events are dropped by the consumer (and it aborts), and clear busy so the UI
    // no longer considers a run active. The thread is reaped by the next StartChat.
    epoch_.fetch_add(1);
    busy_.store(false);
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

void Worker::Push(uint64_t epoch, EventType type, std::string text)
{
    std::lock_guard<std::mutex> lock(mtx_);
    queue_.push(StreamEvent{ type, std::move(text), epoch });
}

void Worker::RunChat(uint64_t epoch, DoneFlag done, std::string apiKey,
                     net::RequestConfig cfg, std::vector<net::ChatMessage> messages)
{
    // This run must abort if it has been superseded (a newer run started, or the
    // UI interrupted us) or if the user pressed Stop.
    auto aborted = [&]() -> bool { return cancel_.load() || epoch_.load() != epoch; };

    net::HttpClient http;
    const std::string url  = cfg.baseUrl + "/chat/completions";
    const std::string body = net::BuildChatRequestBody(cfg, messages);
    const auto headers     = net::BuildHeaders(apiKey, cfg);

    if (apiKey.empty())
    {
        Push(epoch, EventType::Error, "No API key set. Add one in Settings.");
        Push(epoch, EventType::Done, "");
        if (epoch_.load() == epoch) busy_.store(false);
        done->store(true);
        return;
    }

    if (cfg.stream)
    {
        net::SseParser parser;
        // Buffer for incomplete trailing UTF-8 bytes that span SSE event boundaries
        std::string utf8Pending;
        bool sawDone = false;
        auto onChunk = [&](const char* data, size_t len) -> bool
        {
            parser.Feed(data, len, [&](const std::string& payload)
            {
                net::StreamDelta d = net::ParseStreamChunk(payload);
                if (d.done) { sawDone = true; return; }
                if (!d.reasoning.empty()) Push(epoch, EventType::Reasoning, d.reasoning);
                if (!d.content.empty())
                {
                    // Buffer the content and emit only complete UTF-8 sequences
                    utf8Pending += d.content;
                    size_t incomplete = TrailingIncompleteUtf8(utf8Pending);
                    size_t emitLen = (incomplete < utf8Pending.size())
                                     ? utf8Pending.size() - incomplete : 0;
                    if (emitLen > 0)
                    {
                        Push(epoch, EventType::Token, utf8Pending.substr(0, emitLen));
                        utf8Pending.erase(0, emitLen);
                    }
                }
            });
            // Stop reading the moment the stream is logically complete ("[DONE]")
            // or the run is superseded/cancelled — never hold the socket open.
            return !sawDone && !aborted();
        };
        auto onCancel = [&]() -> bool { return aborted(); };

        net::HttpResponse resp = http.PostStream(url, body, headers, onChunk, onCancel, 0);

        // Flush any remaining buffered bytes after the stream ends
        if (!utf8Pending.empty())
            Push(epoch, EventType::Token, utf8Pending);

        if (resp.cancelled)
            Push(epoch, EventType::Status, "cancelled");
        else if (!resp.error.empty())
            Push(epoch, EventType::Error, resp.error);
        else if (resp.status < 200 || resp.status >= 300)
            Push(epoch, EventType::Error, "HTTP " + std::to_string(resp.status));
    }
    else
    {
        net::HttpResponse resp = http.Post(url, body, headers, cfg.timeoutSec);
        net::ChatResult cr = net::ParseChatResponse(resp.body, resp.status);
        if (!cr.error.empty())
            Push(epoch, EventType::Error, cr.error);
        else
            Push(epoch, EventType::Token, cr.content);
    }

    Push(epoch, EventType::Done, "");
    if (epoch_.load() == epoch) busy_.store(false);
    done->store(true);
}

} // namespace dione::core
