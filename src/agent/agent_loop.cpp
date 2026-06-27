#include "agent/agent_loop.h"
#include "net/http_client.h"

#include <nlohmann/json.hpp>

#include <sstream>

namespace dione::agent {
using nlohmann::json;

namespace {
bool ToolEnabled(const AgentConfig& cfg, const std::string& name)
{
    if (cfg.enabledTools.empty()) return true; // empty == all tools enabled
    for (const auto& t : cfg.enabledTools)
        if (t == name) return true;
    return false;
}
} // namespace

std::vector<net::ChatMessage> RunAgentLoop(const AgentConfig& cfg,
                                           const std::vector<net::ChatMessage>& messages,
                                           PermissionGate& gate,
                                           const AgentEventSink& sink,
                                           const std::atomic<bool>& cancel)
{
    std::vector<net::ChatMessage> transcript;
    // Add system message if provided
    if (!cfg.systemPrompt.empty())
        transcript.push_back({ "system", cfg.systemPrompt, "", "", "" });
    for (const auto& m : messages)
        transcript.push_back(m);

    net::HttpClient http;

    for (int iter = 0; iter < cfg.maxIterations; ++iter)
    {
        if (cancel.load())
        {
            if (sink) sink({ AgentEventType::Status, "cancelled", "" });
            break;
        }

        // Build request with tool definitions
        net::RequestConfig req = cfg.requestCfg;
        req.model = cfg.model;
        req.stream = true;

        std::string body = net::BuildChatRequestBody(req, transcript);

        // Inject tool definitions into the JSON
        try
        {
            json j = json::parse(body);
            json toolsArr = json::array();
            for (const auto& t : AllTools())
            {
                if (!ToolEnabled(cfg, t.name)) continue;
                json jt;
                jt["type"] = "function";
                jt["function"]["name"] = t.name;
                jt["function"]["description"] = t.description;
                jt["function"]["parameters"] = json::parse(t.parametersJson);
                toolsArr.push_back(std::move(jt));
            }
            j["tools"] = toolsArr;
            j["tool_choice"] = "auto";
            body = j.dump();
        }
        catch (...) {}

        auto headers = net::BuildHeaders(cfg.apiKey, req);

        // Collect streaming response
        std::string content;
        std::string reasoning;
        std::vector<json> toolCalls;  // accumulated tool call dicts

        net::SseParser parser;
        bool sawDone = false;
        auto onChunk = [&](const char* data, size_t len) -> bool
        {
            if (cancel.load()) return false;
            parser.Feed(data, len, [&](const std::string& payload)
            {
                net::StreamDelta d = net::ParseStreamChunk(payload);
                if (d.done) { sawDone = true; return; }
                if (!d.reasoning.empty())
                {
                    reasoning += d.reasoning;
                    if (sink) sink({ AgentEventType::Reasoning, d.reasoning, "" });
                }
                if (!d.content.empty())
                {
                    content += d.content;
                    if (sink) sink({ AgentEventType::Token, d.content, "" });
                }

                // Parse tool calls from the JSON chunk
                try
                {
                    json j = json::parse(payload);
                    if (j.contains("choices") && j["choices"].is_array() &&
                        !j["choices"].empty())
                    {
                        const auto& c = j["choices"][0];
                        if (c.contains("delta") && c["delta"].contains("tool_calls"))
                        {
                            for (const auto& tc : c["delta"]["tool_calls"])
                            {
                                // Tool call deltas come as fragments; accumulate
                                int idx = tc.value("index", 0);
                                while ((int)toolCalls.size() <= idx)
                                    toolCalls.push_back(json::object());
                                auto& t = toolCalls[idx];
                                if (!tc.value("id", std::string()).empty())
                                    t["id"] = tc["id"];
                                if (tc.contains("type"))
                                    t["type"] = tc["type"];
                                if (tc.contains("function"))
                                {
                                    const auto& fn = tc["function"];
                                    if (!fn.value("name", std::string()).empty())
                                        t["function"]["name"] = fn["name"];
                                    if (fn.contains("arguments") && !fn["arguments"].is_null())
                                        t["function"]["arguments"] =
                                            t["function"].value("arguments", "") + fn["arguments"].get<std::string>();
                                }
                            }
                        }
                    }
                }
                catch (...) {}
            });
            // Stop reading as soon as the stream is complete ("[DONE]") so the
            // socket isn't held open after the final token, or on cancel.
            return !sawDone && !cancel.load();
        };

        auto onCancel = [&cancel]() -> bool { return cancel.load(); };

        auto resp = http.PostStream(cfg.requestCfg.baseUrl + "/chat/completions",
                                    body, headers, onChunk, onCancel, 0);

        if (resp.cancelled || cancel.load())
        {
            if (sink) sink({ AgentEventType::Status, "cancelled", "" });
            break;
        }

        if (!resp.error.empty())
        {
            if (sink) sink({ AgentEventType::Error, resp.error, "" });
            break;
        }

        // If there are tool calls, execute them
        if (!toolCalls.empty())
        {
            // Build the assistant message WITH tool_calls (proper API format)
            {
                json assistantMsg;
                assistantMsg["role"] = "assistant";
                assistantMsg["content"] = content;

                json tcsArr = json::array();
                for (const auto& tc : toolCalls)
                {
                    json t = tc;
                    if (!t.contains("type"))
                        t["type"] = "function";
                    tcsArr.push_back(t);
                }
                assistantMsg["tool_calls"] = tcsArr;

                net::ChatMessage asstMsg;
                asstMsg.role = "assistant";
                asstMsg.content = content;
                asstMsg.toolCalls = assistantMsg["tool_calls"].dump();
                transcript.push_back(std::move(asstMsg));
            }

            // Execute each tool call
            for (const auto& tc : toolCalls)
            {
                if (cancel.load()) break;

                std::string toolName = tc["function"].value("name", "unknown");
                std::string toolArgs = tc["function"].value("arguments", "{}");
                std::string toolId   = tc.value("id", "");

                bool destructive = (toolName == "write_file" || toolName == "edit_file" ||
                                    toolName == "delete_file" || toolName == "run_command");

                if (sink)
                    sink({ AgentEventType::ToolCallStarted, toolName + " " + toolArgs, toolName });

                if (!ToolEnabled(cfg, toolName))
                {
                    if (sink)
                        sink({ AgentEventType::ToolCallResult,
                              "Tool disabled for this workspace", toolName });
                    transcript.push_back({ "tool", "Tool disabled for this workspace.", "", toolId, "" });
                    continue;
                }

                if (!gate.ShouldAutoApprove(toolName, destructive))
                {
                    PermissionRequest pr;
                    pr.toolName = toolName;
                    pr.toolArgs = toolArgs;
                    pr.destructive = destructive;
                    pr.description = toolName + ": " + toolArgs.substr(0, 200);
                    if (toolName == "run_command")
                    {
                        try
                        {
                            json a = json::parse(toolArgs);
                            pr.detail = "Command:\n" + a.value("command", toolArgs);
                        }
                        catch (...) { pr.detail = toolArgs; }
                    }
                    else if (toolName == "edit_file")
                    {
                        try
                        {
                            json a = json::parse(toolArgs);
                            pr.detail = a.value("path", "") + "\n\nFind:\n---\n" +
                                        a.value("old_text", "") + "\n---\nReplace with:\n---\n" +
                                        a.value("new_text", "") + "\n---";
                        }
                        catch (...) {}
                    }

                    PermissionResponse prResp = gate.RequestApproval(pr);
                    if (!prResp.approved)
                    {
                        if (sink)
                            sink({ AgentEventType::ToolCallResult,
                                  "Denied by user", toolName });
                        // Add tool result message
                        transcript.push_back({ "tool", "Denied by user.", "", toolId, "" });
                        continue;
                    }
                }

                ToolResult result = ExecuteTool(toolName, toolArgs, cfg.workspaceRoot);

                if (sink)
                    sink({ AgentEventType::ToolCallResult,
                          result.content, toolName });

                // Add tool result message (role=tool, tool_call_id set)
                transcript.push_back({ "tool", result.content, "", toolId, "" });
            }

            // Loop again to send tool results back
            continue;
        }

        // No tool calls — final assistant response
        if (!content.empty())
        {
            net::ChatMessage finalMsg;
            finalMsg.role = "assistant";
            finalMsg.content = content;
            transcript.push_back(std::move(finalMsg));
        }

        if (sink) sink({ AgentEventType::Done, "", "" });
        break;
    }

    return transcript;
}

} // namespace dione::agent
