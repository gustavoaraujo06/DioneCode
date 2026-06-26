#include "agent/tools.h"
#include "agent/workspace.h"

#include <nlohmann/json.hpp>

#include <fstream>
#include <regex>
#include <sstream>
#include <cstdio>
#include <cstdlib>
#include <thread>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace dione::agent {
using nlohmann::json;

namespace {

// ---- tool schemas ----------------------------------------------------------

json ReadFileSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path", { { "type", "string" }, { "description", "Relative file path inside the workspace." } } }
        } },
        { "required", { "path" } }
    };
}

json WriteFileSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path",    { { "type", "string" }, { "description", "Relative file path to write." } } },
            { "content", { { "type", "string" }, { "description", "Content to write." } } }
        } },
        { "required", { "path", "content" } }
    };
}

json EditFileSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path",      { { "type", "string" }, { "description", "Relative file path." } } },
            { "old_text",  { { "type", "string" }, { "description", "Exact text to find and replace." } } },
            { "new_text",  { { "type", "string" }, { "description", "Replacement text." } } }
        } },
        { "required", { "path", "old_text", "new_text" } }
    };
}

json ListDirectorySchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path", { { "type", "string" }, { "description", "Relative directory path (empty for root)." } } }
        } }
    };
}

json SearchSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "pattern", { { "type", "string" }, { "description", "Regex pattern to search for." } } },
            { "path",    { { "type", "string" }, { "description", "Relative directory to search in (empty = root)." } } },
            { "include", { { "type", "string" }, { "description", "File glob pattern, e.g. *.cpp" } } }
        } },
        { "required", { "pattern" } }
    };
}

json CreateFileSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path",    { { "type", "string" }, { "description", "Relative file path to create." } } },
            { "content", { { "type", "string" }, { "description", "Optional initial content." } } }
        } },
        { "required", { "path" } }
    };
}

json DeleteFileSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "path", { { "type", "string" }, { "description", "Relative file path to delete." } } }
        } },
        { "required", { "path" } }
    };
}

json RunCommandSchema()
{
    return {
        { "type", "object" },
        { "properties", {
            { "command",  { { "type", "string" }, { "description", "Command to run (cd'd to workspace root)." } } },
            { "timeout",  { { "type", "integer" }, { "description", "Timeout in seconds (default 30)." } } }
        } },
        { "required", { "command" } }
    };
}

// ---- tool execution --------------------------------------------------------

ToolResult DoReadFile(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel = args.value("path", std::string());
    auto resolved = ws.Resolve(rel);
    if (resolved.empty())
        return { "Error: path escapes workspace: " + rel, true };

    std::string content = ws.ReadFile(rel);
    if (content.empty())
    {
        // Check if file actually exists (empty file is valid)
        if (!ws.Exists(rel))
            return { "Error: file not found: " + rel, true };
    }
    return { content, false };
}

ToolResult DoWriteFile(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel = args.value("path", std::string());
    std::string content = args.value("content", std::string());
    if (ws.Resolve(rel).empty())
        return { "Error: path escapes workspace: " + rel, true };

    if (ws.WriteFile(rel, content))
        return { "Wrote " + std::to_string(content.size()) + " bytes to " + rel, false };
    return { "Error: failed to write " + rel, true };
}

ToolResult DoEditFile(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel  = args.value("path", std::string());
    std::string oldT = args.value("old_text", std::string());
    std::string newT = args.value("new_text", std::string());
    if (ws.Resolve(rel).empty())
        return { "Error: path escapes workspace: " + rel, true };

    std::string content = ws.ReadFile(rel);
    if (content.empty() && !ws.Exists(rel))
        return { "Error: file not found: " + rel, true };

    size_t pos = content.find(oldT);
    if (pos == std::string::npos)
        return { "Error: old_text not found in file. It must match exactly.", true };

    content.replace(pos, oldT.size(), newT);
    if (ws.WriteFile(rel, content))
        return { "Replaced 1 occurrence in " + rel, false };
    return { "Error: failed to write " + rel, true };
}

ToolResult DoListDirectory(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel = args.value("path", std::string());
    auto resolved = ws.Resolve(rel.empty() ? "." : rel);
    if (resolved.empty())
        return { "Error: path escapes workspace: " + rel, true };

    std::error_code ec;
    if (!std::filesystem::is_directory(resolved, ec))
        return { "Error: not a directory: " + rel, true };

    std::ostringstream ss;
    for (const auto& de : std::filesystem::directory_iterator(resolved, ec))
    {
        ss << (de.is_directory(ec) ? "[D] " : "[F] ")
           << de.path().filename().string() << "\n";
    }
    return { ss.str(), false };
}

ToolResult DoSearch(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string pattern = args.value("pattern", std::string());
    std::string rel   = args.value("path", std::string());
    std::string include = args.value("include", std::string());

    auto base = ws.Resolve(rel.empty() ? "." : rel);
    if (base.empty())
        return { "Error: path escapes workspace: " + rel, true };

    std::error_code ec;
    if (!std::filesystem::is_directory(base, ec))
        return { "Error: not a directory: " + rel, true };

    try
    {
        std::regex re(pattern, std::regex::ECMAScript | std::regex::optimize);
        std::ostringstream ss;
        int total = 0;

        for (const auto& de : std::filesystem::recursive_directory_iterator(base, ec))
        {
            if (de.is_directory()) continue;
            auto rp = std::filesystem::relative(de.path(), ws.Root()).string();

            if (!include.empty())
            {
                // Simple glob match: '*' and '?'
                auto fn = de.path().filename().string();
                // Very basic: just check extension or exact match
                bool match = false;
                if (include == fn) match = true;
                else if (include.size() >= 2 && include.front() == '*' && include.substr(1) ==
                         de.path().extension().string()) match = true;
                else if (include.find('*') == std::string::npos && include == fn) match = true;
                if (!match) continue;
            }

            std::ifstream f(de.path());
            if (!f) continue;
            std::string line;
            int ln = 0;
            while (std::getline(f, line))
            {
                ++ln;
                if (std::regex_search(line, re))
                {
                    ss << rp << ":" << ln << ": " << line.substr(0, 200) << "\n";
                    if (++total >= 200)
                    {
                        ss << "... (truncated at 200 matches)\n";
                        return { ss.str(), false };
                    }
                }
            }
        }
        if (total == 0)
            ss << "(no matches)\n";
        return { ss.str(), false };
    }
    catch (const std::regex_error& e)
    {
        return { std::string("Invalid regex: ") + e.what(), true };
    }
}

ToolResult DoCreateFile(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel = args.value("path", std::string());
    std::string content = args.value("content", std::string());
    if (ws.Resolve(rel).empty())
        return { "Error: path escapes workspace: " + rel, true };

    if (ws.Exists(rel))
        return { "Error: file already exists: " + rel, true };

    if (ws.WriteFile(rel, content))
        return { "Created " + rel, false };
    return { "Error: failed to create " + rel, true };
}

ToolResult DoDeleteFile(const json& args, const std::string& root)
{
    Workspace ws(root);
    std::string rel = args.value("path", std::string());
    if (ws.Resolve(rel).empty())
        return { "Error: path escapes workspace: " + rel, true };

    if (!ws.Exists(rel))
        return { "Error: file not found: " + rel, true };

    if (ws.RemoveFile(rel))
        return { "Deleted " + rel, false };
    return { "Error: failed to delete " + rel, true };
}

ToolResult DoRunCommand(const json& args, const std::string& root)
{
    std::string cmd = args.value("command", std::string());
    int timeout = args.value("timeout", 30);

    // Create a pipe for stdout+stderr
    HANDLE hRead, hWrite;
    SECURITY_ATTRIBUTES sa = { sizeof(sa), nullptr, TRUE };
    if (!CreatePipe(&hRead, &hWrite, &sa, 0))
        return { "Error: failed to create pipe", true };

    SetHandleInformation(hRead, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si = { sizeof(si) };
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdOutput = hWrite;
    si.hStdError  = hWrite;

    PROCESS_INFORMATION pi = {};
    std::string cmdLine = "cmd.exe /C \"" + cmd + "\"";
    std::vector<char> cmdBuf(cmdLine.begin(), cmdLine.end());
    cmdBuf.push_back('\0');

    std::string workDir = root;

    if (!CreateProcessA(nullptr, cmdBuf.data(), nullptr, nullptr, TRUE,
                        CREATE_NO_WINDOW, nullptr,
                        workDir.empty() ? nullptr : workDir.c_str(),
                        &si, &pi))
    {
        CloseHandle(hRead);
        CloseHandle(hWrite);
        return { "Error: failed to start process (code " + std::to_string(GetLastError()) + ")", true };
    }

    CloseHandle(hWrite);

    // Read stdout concurrently on a reader thread so the child can't deadlock
    // filling the pipe buffer while we wait on the process.
    std::string output;
    char buf[8192];
    auto readerFn = [&]()
    {
        DWORD read = 0;
        while (ReadFile(hRead, buf, sizeof(buf) - 1, &read, nullptr) && read > 0)
        {
            buf[read] = '\0';
            output += buf;
        }
    };
    std::thread reader(readerFn);

    // Wait for the process with timeout
    DWORD wait = WaitForSingleObject(pi.hProcess, timeout * 1000);
    bool timedOut = (wait == WAIT_TIMEOUT);

    if (timedOut)
    {
        TerminateProcess(pi.hProcess, 1);
        output += "\n[Process timed out after " + std::to_string(timeout) + "s]";
    }

    // The reader thread exits when the pipe is closed (process terminated).
    reader.join();

    DWORD exitCode = 0;
    GetExitCodeProcess(pi.hProcess, &exitCode);

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(hRead);

    std::ostringstream result;
    result << output;
    if (!output.empty() && output.back() != '\n') result << '\n';
    result << "[Exit code: " << exitCode << "]";
    return { result.str(), exitCode != 0 };
}

} // namespace

std::vector<ToolDef> AllTools()
{
    std::vector<ToolDef> tools;

    tools.push_back({ "read_file",
        "Read the contents of a file inside the workspace.",
        ReadFileSchema().dump() });

    tools.push_back({ "write_file",
        "Write content to a file inside the workspace. Creates or overwrites.",
        WriteFileSchema().dump() });

    tools.push_back({ "edit_file",
        "Find and replace exact text in a file. old_text must match exactly (including whitespace).",
        EditFileSchema().dump() });

    tools.push_back({ "list_directory",
        "List files and directories inside a workspace directory.",
        ListDirectorySchema().dump() });

    tools.push_back({ "search",
        "Search files in the workspace for a regex pattern.",
        SearchSchema().dump() });

    tools.push_back({ "create_file",
        "Create a new file inside the workspace (fails if it already exists).",
        CreateFileSchema().dump() });

    tools.push_back({ "delete_file",
        "Delete a file inside the workspace.",
        DeleteFileSchema().dump() });

    tools.push_back({ "run_command",
        "Run a shell command (cmd.exe) in the workspace root directory.",
        RunCommandSchema().dump() });

    return tools;
}

ToolResult ExecuteTool(const std::string& name,
                       const std::string& argsJson,
                       const std::string& workspaceRoot)
{
    json args;
    if (!argsJson.empty())
    {
        try { args = json::parse(argsJson); }
        catch (...) { return { "Error: invalid JSON arguments", true }; }
    }

    if (name == "read_file")       return DoReadFile(args, workspaceRoot);
    if (name == "write_file")      return DoWriteFile(args, workspaceRoot);
    if (name == "edit_file")       return DoEditFile(args, workspaceRoot);
    if (name == "list_directory")  return DoListDirectory(args, workspaceRoot);
    if (name == "search")          return DoSearch(args, workspaceRoot);
    if (name == "create_file")     return DoCreateFile(args, workspaceRoot);
    if (name == "delete_file")     return DoDeleteFile(args, workspaceRoot);
    if (name == "run_command")     return DoRunCommand(args, workspaceRoot);

    return { "Unknown tool: " + name, true };
}

} // namespace dione::agent