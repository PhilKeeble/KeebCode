#pragma once
#include "core/MessageQueue.hpp"
#include "history/Journal.hpp"
#include "tools/Web.hpp"
#include <optional>
#include <string_view>

namespace keeb {
struct Replay {
    Position position;
    Json state;
    Session session;
    web::Links web_links;
    Tokens tokens;
    std::string request;
    std::string last_catalog;
    std::vector<std::string> details;
    std::optional<std::string> question;
    MessageQueue queued;
    bool loop_detected = false;
    bool counted = false, summary_attempted = false;
};

struct Listing {
    std::filesystem::path path;
    std::string label;
};

std::vector<Listing> list_history(const std::filesystem::path& directory, std::string_view prefix);
// Stop at a request to reconstruct only that body. Full playback never runs tools.
Replay replay(const std::filesystem::path& path, int request = 0);
}
