#include "agent/permissions.h"

#include <algorithm>

namespace dione::agent {

PermissionGate::PermissionGate() = default;

PermissionResponse PermissionGate::RequestApproval(const PermissionRequest& req)
{
    std::unique_lock<std::mutex> lock(mtx_);
    currentReq_ = req;
    pending_ = true;
    answer_.reset();

    // Block until the UI responds or the gate is cancelled
    cv_.wait(lock, [&] { return answer_.has_value(); });

    PermissionResponse resp = *answer_;
    pending_ = false;
    answer_.reset();
    return resp;
}

bool PermissionGate::HasPending() const
{
    std::lock_guard<std::mutex> lock(mtx_);
    return pending_;
}

PermissionRequest PermissionGate::PendingRequest() const
{
    std::lock_guard<std::mutex> lock(mtx_);
    return currentReq_;
}

void PermissionGate::Respond(const PermissionResponse& resp)
{
    {
        std::lock_guard<std::mutex> lock(mtx_);
        answer_ = resp;
    }
    cv_.notify_one();
}

void PermissionGate::CancelPending()
{
    {
        std::lock_guard<std::mutex> lock(mtx_);
        if (!pending_) return;
        answer_ = PermissionResponse{ false, false };
    }
    cv_.notify_one();
}

void PermissionGate::SetRememberFor(const std::string& toolName, bool destructive)
{
    std::lock_guard<std::mutex> lock(mtx_);
    auto key = std::make_pair(toolName, destructive);
    if (std::find(remembered_.begin(), remembered_.end(), key) == remembered_.end())
        remembered_.push_back(key);
}

bool PermissionGate::ShouldAutoApprove(const std::string& toolName, bool destructive)
{
    // Check remembered approvals first (from "Approve All" button)
    {
        std::lock_guard<std::mutex> lock(mtx_);
        auto key = std::make_pair(toolName, destructive);
        if (std::find(remembered_.begin(), remembered_.end(), key) != remembered_.end())
            return true;
    }

    PermissionMode m = mode_.load();
    switch (m)
    {
    case PermissionMode::AskAlways:
        return false;
    case PermissionMode::AutoReads:
    {
        // Auto-approve non-destructive reads
        if (!destructive)
        {
            if (toolName == "read_file" || toolName == "list_directory" ||
                toolName == "search")
                return true;
        }
        return false;
    }
    case PermissionMode::FullAuto:
        return true;
    }
    return false;
}

} // namespace dione::agent
