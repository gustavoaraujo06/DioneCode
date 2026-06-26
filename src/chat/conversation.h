#pragma once

// Conversation model: Messages (with optional tool_calls), Conversation lists,
// and JSON-based persistence to %APPDATA%\DioneCode\history\*.json.

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dione::chat {

struct ToolCall
{
    std::string id;
    std::string name;
    std::string arguments;   // JSON string
    std::string result;      // tool execution result (populated after run)
    std::string status;      // "pending" | "running" | "done" | "error"
};

struct Message
{
    std::string role;        // "system" | "user" | "assistant" | "tool"
    std::string content;
    std::string reasoning;   // reasoning/thinking text
    std::string name;        // optional (tool name for tool-role messages)
    std::string toolCallId;  // for tool-role messages

    std::vector<ToolCall> toolCalls;  // assistant tool_calls
};

struct Conversation
{
    std::string              id;
    std::string              title;
    std::vector<Message>     messages;
    std::chrono::system_clock::time_point createdAt;
    std::chrono::system_clock::time_point modifiedAt;
};

// ---- Factory ----
Conversation NewConversation();

// ---- Persistence (filesystem-based, JSON) ----
// All paths below are relative to HistoryDir() (%APPDATA%\DioneCode\history).

Conversation LoadConversation(const std::filesystem::path& filePath);
bool         SaveConversation(const Conversation& conv, const std::filesystem::path& filePath);
bool         DeleteConversation(const std::filesystem::path& filePath);
bool         RenameConversation(const std::filesystem::path& filePath, const std::string& newTitle);

// List all *.json files in the history directory, sorted newest-first.
std::vector<std::filesystem::path> ListConversations(const std::filesystem::path& historyDir);

// Auto-title: take the first user message, truncate to ~60 chars.
std::string DeriveTitle(const Conversation& conv);

// Slugify a string for use as a filename stem (alphanum + hyphens only).
std::string Slugify(const std::string& s);

} // namespace dione::chat