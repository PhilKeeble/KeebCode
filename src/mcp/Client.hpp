#pragma once
#include "data/Json.hpp"
#include "host/LineProcess.hpp"
#include <functional>
#include <map>
#include <stop_token>
#include <string>
#include <vector>

namespace keeb::mcp {
struct Reply {
    bool error = false;
    std::string text;
};

// One stdio MCP server. Protocol and model-facing tool names stay independent
// of the OS process implementation and of any particular MCP server.
class Client {
public:
    using Event = std::function<void(const std::string&)>;
    Client(std::string name, const std::vector<std::string>& command,
           std::stop_token stop, Event event = {});
    bool owns(std::string_view qualified) const;
    std::size_t size() const { return schemas_.size(); }
    Json::Array definitions() const;
    Reply call(std::string_view qualified, const std::string& encoded,
               std::stop_token stop, Event event = {});
private:
    Json request(const std::string& method, Json params, std::stop_token stop,
                 std::optional<int> timeout, const Event& event);
    std::string name_;
    LineProcess process_;
    int next_id_ = 0;
    std::map<std::string, Json, std::less<>> schemas_;
};
}
