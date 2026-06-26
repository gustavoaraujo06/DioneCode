#pragma once

// Background request worker. ImGui runs single-threaded on the UI thread, so all
// network I/O happens here on a separate thread. The worker streams a chat
// completion and pushes StreamEvents onto a thread-safe queue that the UI drains
// once per frame. Phase 4 extends this with the tool-calling agent loop.

#include "net/openrouter.h"

#include <atomic>
#include <mutex>
#include <queue>
#include <string>
#include <thread>
#include <vector>

namespace dione::core {

enum class EventType
{
    Status,     // informational (e.g. "connecting", "cancelled")
    Token,      // incremental assistant content
    Reasoning,  // incremental reasoning content
    Done,       // request finished (success or handled error)
    Error,      // transport/API error; text holds the message
};

struct StreamEvent
{
    EventType   type;
    std::string text;
};

class Worker
{
public:
    Worker();
    ~Worker();

    Worker(const Worker&) = delete;
    Worker& operator=(const Worker&) = delete;

    // Begin a streaming (or non-streaming, per cfg.stream) chat request. Cancels
    // and replaces any request already in flight.
    void StartChat(std::string apiKey, net::RequestConfig cfg,
                   std::vector<net::ChatMessage> messages);

    // Request cancellation of the in-flight request.
    void Cancel();

    bool Busy() const { return busy_.load(); }

    // Drain all queued events (call once per UI frame).
    std::vector<StreamEvent> Poll();

private:
    void JoinThread();
    void RunChat(std::string apiKey, net::RequestConfig cfg,
                 std::vector<net::ChatMessage> messages);
    void Push(EventType type, std::string text);

    std::thread             thread_;
    mutable std::mutex      mtx_;
    std::queue<StreamEvent> queue_;
    std::atomic<bool>       busy_{ false };
    std::atomic<bool>       cancel_{ false };
};

} // namespace dione::core
