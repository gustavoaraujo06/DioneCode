#include "agent/workspace.h"

#include <algorithm>
#include <fstream>

namespace dione::agent {
namespace fs = std::filesystem;

Workspace::Workspace(const fs::path& root) : root_(fs::absolute(root))
{
    std::error_code ec;
    fs::create_directories(root_, ec);
    // Store the canonical form so Resolve doesn't re-canonicalize the root every call.
    root_ = fs::weakly_canonical(root_, ec);
}

fs::path Workspace::Resolve(const std::string& relative) const
{
    if (relative.empty()) return root_;
    if (root_.empty()) return {};

    // Reject drive letters and ADS (colon) — covers "C:", "C:\", "file:stream"
    if (relative.find(':') != std::string::npos) return {};

    // Normalize backslashes to forward-slashes (allow Windows-style relative paths)
    std::string norm;
    norm.reserve(relative.size());
    for (char c : relative)
        norm.push_back(c == '\\' ? '/' : c);

    // Build candidate and canonicalize — this resolves "..", ".", redundant slashes
    fs::path candidate = root_ / norm;
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(candidate, ec);
    if (ec) return {};

    // Verify canonical path is inside root_ (lexicographic prefix match)
    auto mismatch = std::mismatch(root_.begin(), root_.end(),
                                   canonical.begin(), canonical.end());
    if (mismatch.first != root_.end())
        return {};  // canonical escapes root

    // Deny reparse points (symlinks/junctions) inside the resolved path.
    // Walk from root to canonical, checking each component that exists on disk.
    fs::path check = root_;
    auto it = mismatch.second;
    // If root_ and canonical share the same begin(), start from mismatch point;
    // otherwise start from canonical.begin() to cover full-path edge cases.
    if (it == canonical.end())
        return canonical;  // relative resolved to root itself

    for (; it != canonical.end(); ++it)
    {
        check /= *it;
        std::error_code rec;
        if (fs::exists(check, rec) && fs::is_symlink(check, rec))
            return {};  // reject symlinks within the sandbox
    }

    // Return the CANONICAL path — prevents TOCTOU between check and use
    return canonical;
}

bool Workspace::IsInsideRoot(const fs::path& p) const
{
    return !Resolve(fs::relative(p, root_).string()).empty();
}

bool Workspace::Exists(const std::string& relative) const
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    std::error_code ec;
    return fs::exists(p, ec);
}

bool Workspace::IsDirectory(const std::string& relative) const
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    std::error_code ec;
    return fs::is_directory(p, ec);
}

std::string Workspace::ReadFile(const std::string& relative) const
{
    auto p = Resolve(relative);
    if (p.empty()) return {};
    std::ifstream f(p, std::ios::binary);
    if (!f) return {};
    return std::string((std::istreambuf_iterator<char>(f)),
                        std::istreambuf_iterator<char>());
}

bool Workspace::WriteFile(const std::string& relative, const std::string& content)
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    // Create parent directories if needed
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(content.data(), content.size());
    return static_cast<bool>(f);
}

bool Workspace::CreateDirectory(const std::string& relative)
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    std::error_code ec;
    return fs::create_directories(p, ec);
}

bool Workspace::RemoveFile(const std::string& relative)
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    std::error_code ec;
    return fs::remove(p, ec);
}

bool Workspace::RemoveDirectory(const std::string& relative)
{
    auto p = Resolve(relative);
    if (p.empty()) return false;
    std::error_code ec;
    return fs::remove_all(p, ec) > 0;
}

} // namespace dione::agent