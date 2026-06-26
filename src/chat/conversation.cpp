#include "chat/conversation.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <fstream>
#include <sstream>

namespace dione::chat {
namespace fs = std::filesystem;
using nlohmann::json;

// ---- helpers ---------------------------------------------------------------

static std::string NowIso()
{
    auto t = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::ostringstream ss;
    std::tm gmt = {};
    gmtime_s(&gmt, &t);
    ss << std::put_time(&gmt, "%Y-%m-%dT%H:%M:%SZ");
    return ss.str();
}

static std::chrono::system_clock::time_point ParseIso(const std::string& s)
{
    std::tm tm = {};
    std::istringstream ss(s);
    ss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%SZ");
    if (ss.fail()) return {};
    return std::chrono::system_clock::from_time_t(_mkgmtime(&tm));
}

// ---- Conversation ----------------------------------------------------------

Conversation NewConversation()
{
    Conversation c;
    c.id = NowIso();
    // Could use a UUID, but a timestamp + random is simple enough.
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    c.id = std::to_string(ms);
    c.title = "New conversation";
    c.createdAt = std::chrono::system_clock::now();
    c.modifiedAt = c.createdAt;
    return c;
}

// ---- serialization ---------------------------------------------------------

static json ToJson(const ToolCall& tc)
{
    json j;
    j["id"]        = tc.id;
    j["name"]      = tc.name;
    j["arguments"] = tc.arguments;
    if (!tc.result.empty()) j["result"] = tc.result;
    if (!tc.status.empty()) j["status"] = tc.status;
    return j;
}

static ToolCall ToolCallFromJson(const json& j)
{
    ToolCall tc;
    tc.id        = j.value("id", std::string());
    tc.name      = j.value("name", std::string());
    tc.arguments = j.value("arguments", std::string());
    tc.result    = j.value("result", std::string());
    tc.status    = j.value("status", std::string());
    return tc;
}

static json ToJson(const Message& m)
{
    json j;
    j["role"]    = m.role;
    j["content"] = m.content;
    if (!m.reasoning.empty()) j["reasoning"] = m.reasoning;
    if (!m.name.empty())      j["name"]      = m.name;
    if (!m.toolCallId.empty()) j["tool_call_id"] = m.toolCallId;
    if (!m.toolCalls.empty())
    {
        json arr = json::array();
        for (const auto& tc : m.toolCalls)
            arr.push_back(ToJson(tc));
        j["tool_calls"] = arr;
    }
    return j;
}

static Message MessageFromJson(const json& j)
{
    Message m;
    m.role    = j.value("role", std::string());
    m.content = j.value("content", std::string());
    m.reasoning = j.value("reasoning", std::string());
    m.name      = j.value("name", std::string());
    m.toolCallId = j.value("tool_call_id", std::string());
    if (j.contains("tool_calls") && j["tool_calls"].is_array())
    {
        for (const auto& t : j["tool_calls"])
            m.toolCalls.push_back(ToolCallFromJson(t));
    }
    return m;
}

static json ToJson(const Conversation& c)
{
    json j;
    j["id"]      = c.id;
    j["title"]   = c.title;
    j["created"] = NowIso(); // not accurate for loaded ones, but simplifies saving
    j["modified"] = NowIso();

    // Preserve original timestamps if available
    {
        auto ct = std::chrono::system_clock::to_time_t(c.createdAt);
        std::ostringstream ss;
        std::tm gmt1 = {};
        gmtime_s(&gmt1, &ct);
        ss << std::put_time(&gmt1, "%Y-%m-%dT%H:%M:%SZ");
        j["created"]  = ss.str();
    }
    {
        auto ct = std::chrono::system_clock::to_time_t(c.modifiedAt);
        std::ostringstream ss;
        std::tm gmt2 = {};
        gmtime_s(&gmt2, &ct);
        ss << std::put_time(&gmt2, "%Y-%m-%dT%H:%M:%SZ");
        j["modified"] = ss.str();
    }

    json arr = json::array();
    for (const auto& m : c.messages)
        arr.push_back(ToJson(m));
    j["messages"] = arr;
    return j;
}

static Conversation ConversationFromJson(const json& j)
{
    Conversation c;
    c.id    = j.value("id", std::string());
    c.title = j.value("title", std::string());
    if (j.contains("created")  && j["created"].is_string())
        c.createdAt  = ParseIso(j["created"].get<std::string>());
    if (j.contains("modified") && j["modified"].is_string())
        c.modifiedAt = ParseIso(j["modified"].get<std::string>());
    if (j.contains("messages") && j["messages"].is_array())
    {
        for (const auto& mj : j["messages"])
            c.messages.push_back(MessageFromJson(mj));
    }
    return c;
}

// ---- CRUD ------------------------------------------------------------------

Conversation LoadConversation(const fs::path& filePath)
{
    std::ifstream f(filePath);
    if (!f) return {};
    json j;
    try { f >> j; }
    catch (...) { return {}; }
    if (!j.is_object()) return {};
    return ConversationFromJson(j);
}

bool SaveConversation(const Conversation& conv, const fs::path& filePath)
{
    std::ofstream f(filePath, std::ios::trunc);
    if (!f) return false;
    f << ToJson(conv).dump(2);
    return static_cast<bool>(f);
}

bool DeleteConversation(const fs::path& filePath)
{
    std::error_code ec;
    return fs::remove(filePath, ec);
}

bool RenameConversation(const fs::path& filePath, const std::string& newTitle)
{
    Conversation c = LoadConversation(filePath);
    if (c.id.empty()) return false;
    c.title = newTitle;
    return SaveConversation(c, filePath);
}

std::vector<fs::path> ListConversations(const fs::path& historyDir)
{
    std::vector<std::pair<fs::file_time_type, fs::path>> entries;
    std::error_code ec;
    for (const auto& de : fs::directory_iterator(historyDir, ec))
    {
        if (!de.is_regular_file()) continue;
        if (de.path().extension() != ".json") continue;
        entries.emplace_back(de.last_write_time(ec), de.path());
    }
    std::sort(entries.begin(), entries.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<fs::path> paths;
    for (auto& e : entries)
        paths.push_back(std::move(e.second));
    return paths;
}

// ---- utilities -------------------------------------------------------------

std::string DeriveTitle(const Conversation& conv)
{
    for (const auto& m : conv.messages)
    {
        if (m.role != "user") continue;
        std::string t = m.content;
        // Take first line, strip leading/trailing whitespace.
        size_t nl = t.find('\n');
        if (nl != std::string::npos) t.erase(nl);
        size_t s = t.find_first_not_of(" \t\r\n");
        size_t e = t.find_last_not_of(" \t\r\n");
        if (s == std::string::npos) continue;
        t = t.substr(s, e - s + 1);
        if (t.size() > 60) { t.erase(57); t += "..."; }
        if (!t.empty()) return t;
    }
    return "New conversation";
}

std::string Slugify(const std::string& s)
{
    std::string out;
    for (char c : s)
    {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '-')
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        else if (c == ' ' || c == '_')
            out += '-';
        else
            continue;
    }
    if (out.empty()) return "untitled";
    if (out.size() > 80) out.erase(80);
    return out;
}

} // namespace dione::chat