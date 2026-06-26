#pragma once

// Workspace sandbox: resolves paths relative to a chosen root directory and
// validates that file operations stay inside it (no traversal / absolute escapes).

#include <filesystem>
#include <string>

namespace dione::agent {

class Workspace
{
public:
    Workspace() = default;
    explicit Workspace(const std::filesystem::path& root);

    const std::filesystem::path& Root() const { return root_; }

    // Resolve a relative path inside the workspace. Returns an empty path if
    // the result would escape the root (.., absolute paths, etc.).
    std::filesystem::path Resolve(const std::string& relative) const;

    // Convenience: check that a path is safe and readable/writable inside root.
    bool IsInsideRoot(const std::filesystem::path& p) const;
    bool Exists(const std::string& relative) const;
    bool IsDirectory(const std::string& relative) const;

    // Read/write helpers for tool dispatch.
    std::string ReadFile(const std::string& relative) const;
    bool        WriteFile(const std::string& relative, const std::string& content);
    bool        CreateDirectory(const std::string& relative);
    bool        RemoveFile(const std::string& relative);
    bool        RemoveDirectory(const std::string& relative);

private:
    std::filesystem::path root_;
};

} // namespace dione::agent