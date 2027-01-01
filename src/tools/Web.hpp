#pragma once
#include "config/Settings.hpp"
#include "data/Json.hpp"
#include "host/Http.hpp"
#include <chrono>
#include <functional>
#include <optional>
#include <set>
#include <stop_token>
#include <string>
#include <string_view>

namespace keeb::web {
using Links = std::set<std::string, std::less<>>;
using Notice = std::function<void(const std::string&)>;

// The controller runs one tool at a time. Only the links belong to a chat.
struct State {
    Links links;
    std::optional<std::chrono::steady_clock::time_point> last_search;
};

// Only links actually returned to the model qualify, including after local replay.
void remember(Links& links, std::string_view result);
std::string search(State& state, const Json& args, const ToolSettings& settings,
                   std::size_t limit, std::stop_token stop, const Notice& notice);
std::string fetch(const Json& args, const Links& links, http::Headers headers,
                  std::size_t limit, std::stop_token stop);
}
