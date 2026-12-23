#pragma once
#include "history/Journal.hpp"
#include <string_view>

namespace keeb {
struct Replay {
    Position position;
    Json state;
    Session session;
    Tokens tokens;
    std::string request;
    std::vector<std::string> details;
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
