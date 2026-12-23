#include "mcp/Client.hpp"
#include <stdexcept>

namespace keeb::mcp {
namespace {
std::string error_text(const Json& value) {
    if (value.is_object() && value.contains("message") && value.at("message").is_string())
        return value.at("message").string();
    return value.dump();
}
}

Json Client::request(const std::string& method, Json params, std::stop_token stop,
                     std::optional<int> timeout, const Event& event) {
    const int id = ++next_id_;
    process_.send(Json{{"jsonrpc", "2.0"}, {"id", id}, {"method", method},
                       {"params", std::move(params)}}.dump());
    try {
        for (;;) {
            auto response = Json::parse(process_.receive(stop, timeout));
            if (!response.is_object()) throw std::runtime_error("MCP sent a non-object message.");
            if (!response.contains("id")) {
                if (event) event(response.dump());
                continue;
            }
            if (response.at("id").integer() != id) continue; // A cancelled call may answer later.
            if (response.contains("error")) throw std::runtime_error("MCP " + method + ": " +
                                                                       error_text(response.at("error")));
            if (!response.contains("result")) throw std::runtime_error("MCP response has no result.");
            return response.at("result");
        }
    } catch (...) {
        if (stop.stop_requested()) {
            try {
                process_.send(Json{{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"},
                                   {"params", Json{{"requestId", id}, {"reason", "Cancelled"}}}}.dump());
            } catch (...) {}
        }
        throw;
    }
}

Client::Client(std::string name, const std::vector<std::string>& command,
               std::stop_token stop, Event event)
    : name_(std::move(name)), process_(command) {
    if (name_.empty()) throw std::runtime_error("MCP server needs a name.");
    auto initialized = request("initialize", {{"protocolVersion", "2025-11-25"},
        {"capabilities", Json::Object{}},
        {"clientInfo", Json{{"name", "keebcode"}, {"version", KEEBCODE_VERSION}}}},
        stop, 15, event);
    if (!initialized.is_object() || !initialized.contains("protocolVersion") ||
        initialized.at("protocolVersion").string() != "2025-11-25")
        throw std::runtime_error("MCP server did not negotiate protocol 2025-11-25.");
    process_.send(Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}.dump());
    std::string cursor;
    for (int page = 0; page < 256; ++page) {
        Json params(Json::Object{});
        if (!cursor.empty()) params["cursor"] = cursor;
        auto listed = request("tools/list", std::move(params), stop, 15, event);
        if (!listed.is_object() || !listed.contains("tools"))
            throw std::runtime_error("MCP tools/list returned no tools.");
        for (const auto& tool : listed.at("tools").array()) {
            const auto& key = tool.at("name").string();
            if (key.empty() || !tool.contains("inputSchema") || !tool.at("inputSchema").is_object())
                throw std::runtime_error("MCP tool has an invalid schema.");
            if (!schemas_.emplace(key, tool).second)
                throw std::runtime_error("MCP tools/list repeated " + key);
        }
        if (!listed.contains("nextCursor") || listed.at("nextCursor").is_null()) return;
        cursor = listed.at("nextCursor").string();
        if (cursor.empty()) return;
    }
    throw std::runtime_error("MCP tools/list exceeded 256 pages.");
}

bool Client::owns(std::string_view qualified) const {
    const auto prefix = name_ + "_";
    return qualified.starts_with(prefix) && schemas_.contains(qualified.substr(prefix.size()));
}

Json::Array Client::definitions() const {
    Json::Array result;
    result.reserve(schemas_.size());
    for (const auto& [name, tool] : schemas_) {
        auto description = tool.contains("description") ? tool.at("description").string() : "";
        Json function{{"name", name_ + "_" + name}, {"description", description},
                      {"parameters", tool.at("inputSchema")}};
        result.emplace_back(Json{{"type", "function"}, {"function", std::move(function)}});
    }
    return result;
}

Reply Client::call(std::string_view qualified, const std::string& encoded,
                   std::stop_token stop, Event event) {
    if (!owns(qualified)) return {true, "ERROR MCP tool unavailable. Reconnect the server."};
    Json args;
    try { args = Json::parse(encoded); }
    catch (const std::exception&) { return {true, "ERROR MCP arguments must be one JSON object."}; }
    if (!args.is_object()) return {true, "ERROR MCP arguments must be one JSON object."};
    const auto prefix = name_ + "_";
    const auto name = std::string(qualified.substr(prefix.size()));
    auto result = request("tools/call", {{"name", name}, {"arguments", std::move(args)}},
                          stop, {}, event);
    if (!result.is_object() || !result.contains("content"))
        return {true, "ERROR MCP tool returned no content."};
    std::string body;
    for (const auto& item : result.at("content").array()) {
        if (!body.empty()) body.push_back('\n');
        if (item.is_object() && item.contains("type") && item.at("type").string() == "text" &&
            item.contains("text")) body += item.at("text").string();
        else body += item.dump();
    }
    if (body.empty() && result.contains("structuredContent"))
        body = result.at("structuredContent").dump();
    const bool error = result.contains("isError") && result.at("isError").boolean();
    return {error, (error ? "ERROR " : "OK ") + body};
}
}
