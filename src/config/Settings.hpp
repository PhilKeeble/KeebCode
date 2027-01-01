#pragma once

#include "host/Http.hpp"
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace keeb {
struct Profile {
    std::string name, model, endpoint, api_key;
    int context = 0;
    int max_tokens = 0;
    bool stream_usage = false;
    bool preserve_thinking = false;
    std::string thinking, thinking_format;
    std::vector<std::string> levels;
    std::map<std::string, double> sampling;
};

struct Compaction {
    bool enabled = true, automatic = false, preview_auto = true;
    int trigger = 95, recent_percent = 30;
    std::string prompt;
};

struct ToolSettings {
    std::vector<std::string> enabled;
    int max_result_bytes = 131072;
    int search_context = 3;
    int web_search_interval_seconds = 20;
    http::Headers web_search_headers, web_fetch_headers;
};

struct HistorySettings {
    bool enabled = true;
    int flush_interval_ms = 1000;
};

struct Settings {
    std::map<std::string, Profile> profiles;
    std::string selected;
    Compaction compaction;
    ToolSettings tools;
    HistorySettings history;
    bool show_usage = true, show_timing = true;

    const Profile& current() const { return profiles.at(selected); }
};

Settings load_settings(const std::filesystem::path& directory);
}
