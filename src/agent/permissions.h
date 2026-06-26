#pragma once

// Permission system for the agent: controls which tool invocations need user
// approval before executing. Supports three modes and a blocking UI handshake.

#include <atomic>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace dione::agent {

enum class PermissionMode
{
    AskAlways,       // prompt for every operation
    AutoReads,       // auto-approve reads (read_file, list_directory, search);
                     // still prompt for writes, deletes, commands
    FullAuto,        // auto-approve everything (dangerous! exec/writes still
                     // have a soft prompt unless explicitly overridden)
};

struct PermissionRequest
{
    std::string toolName;
    std::string toolArgs;    // JSON args string
    std::string description; // human-readable summary
    std::string detail;      // full detail (command text, diff, etc.)
    bool        destructive = false;
};

struct PermissionResponse
{
    bool approved = false;
    bool remember  = false;  // approve all subsequent calls of this kind?
};

// Thread-safe handshake: the worker thread blocks on RequestApproval() while
// the UI thread shows a dialog and calls Respond().
//
// Safety: the UI must drain pending requests every frame and respond. If the
// worker thread is cancelled (e.g. on app shutdown), call CancelPending() from
// the UI thread to release the blocked worker with a "denied" response.
class PermissionGate
{
public:
    PermissionGate();

    // Block until the UI responds. Returns the user's decision.
    PermissionResponse RequestApproval(const PermissionRequest& req);

    // (UI thread) Check if there is a pending request to display.
    bool HasPending() const;
    PermissionRequest PendingRequest() const;

    // (UI thread) Answer the pending request.
    void Respond(const PermissionResponse& resp);

    // (UI thread) Release a blocked worker with a denial (used on cancel/shutdown).
    void CancelPending();

    PermissionMode mode() const { return mode_.load(); }
    void SetMode(PermissionMode m) { mode_.store(m); }

    // Record that the user chose "Approve All" for this tool/category, so
    // future calls with the same (toolName, destructive) signature auto-approve.
    void SetRememberFor(const std::string& toolName, bool destructive);

    // Auto-decision: returns true if this tool should be auto-approved under
    // the current mode or a prior "Approve All" (without showing UI).
    bool ShouldAutoApprove(const std::string& toolName, bool destructive);

private:
    std::atomic<PermissionMode> mode_{ PermissionMode::AskAlways };

    mutable std::mutex        mtx_;
    std::condition_variable   cv_;
    bool                      pending_ = false;
    PermissionRequest         currentReq_;
    std::optional<PermissionResponse> answer_;

    // Remembered approvals (toolName + destructive -> approved)
    std::vector<std::pair<std::string, bool>> remembered_;
};

} // namespace dione::agent