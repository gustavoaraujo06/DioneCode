#pragma once

// Background request worker. ImGui runs single-threaded on the UI thread, so all
// network I/O happens here on a separate thread. The worker streams a chat
// completion and pushes StreamEvents onto a thread-safe queue that the UI drains
// once per frame. Phase 4 extends this with the tool-calling agent loop.

#include "net/openrouter.h"

#include <atomic>
#include <cstdint>
#include <memory>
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
    uint64_t    epoch = 0; // run that produced this event (see Worker::Epoch)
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

    // Abandon the in-flight request without waiting: bumps the epoch (so any
    // remaining events are dropped by the consumer) and signals cancellation.
    // Used when the UI switches away from the active conversation.
    void Interrupt();

    bool Busy() const { return busy_.load(); }

    // Epoch of the most recently started run. Events from older runs are stale.
    uint64_t Epoch() const { return epoch_.load(); }

    // Drain all queued events (call once per UI frame).
    std::vector<StreamEvent> Poll();

private:
    using DoneFlag = std::shared_ptr<std::atomic<bool>>;

    // One background run: its OS thread plus a flag the thread sets when it
    // returns, so finished runs can be joined off the UI thread without blocking.
    struct Run { std::thread thread; DoneFlag done; };

    void RunChat(uint64_t epoch, DoneFlag done, std::string apiKey,
                 net::RequestConfig cfg, std::vector<net::ChatMessage> messages);
    void Push(uint64_t epoch, EventType type, std::string text);
    void ReapFinishedRuns(); // join any retired runs that have already returned

    Run                     run_;       // current run
    std::vector<Run>        retired_;   // superseded runs awaiting reap (normally empty)
    mutable std::mutex      mtx_;
    std::queue<StreamEvent> queue_;
    std::atomic<bool>       busy_{ false };
    std::atomic<bool>       cancel_{ false }; // user pressed Stop (applies to current run)
    std::atomic<uint64_t>   epoch_{ 0 };      // current run id; a run aborts when superseded
};

} // namespace dione::core
