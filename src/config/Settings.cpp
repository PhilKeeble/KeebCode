#include "config/Settings.hpp"
#include "config/Toml.hpp"
#include "host/Http.hpp"
#include "tools/Registry.hpp"
#include <algorithm>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace keeb {
namespace {
using Error = std::runtime_error;
template<class T>
T read(const Table& table, const std::string& key, T fallback) {
    if (!table.contains(key)) return fallback;
    try {
        const auto& value = table.at(key);
        if constexpr (std::is_same_v<T, int>) return value.integer();
        if constexpr (std::is_same_v<T, bool>) return value.boolean();
        if constexpr (std::is_same_v<T, std::string>) return value.string();
    } catch (const std::exception&) { throw Error("Invalid type for " + key); }
}

std::vector<std::string> names(const Table& table, const std::string& key) {
    std::vector<std::string> result;
    if (!table.contains(key)) return result;
    for (const auto& item : table.at(key).array()) {
        if (!item.is_string() || item.string().find_first_not_of(" \t") == std::string::npos ||
            item.string().find_first_of("\r\n") != std::string::npos ||
            std::ranges::find(result, item.string()) != result.end())
            throw Error("Expected distinct, non-empty names for " + key);
        result.push_back(item.string());
    }
    return result;
}

http::Headers web_headers(const Tables& app, const std::string& key) {
    const auto it = app.find(key);
    if (it == app.end()) return {};
    const auto& table = it->second;
    const auto section = "[" + key + "]";
    if (table.keys().size() > 100) throw Error(section + " accepts up to 100 headers.");
    http::Headers result;
    std::set<std::string> seen;
    for (const auto& name : table.keys()) {
        if (!http::valid_header_name(name)) throw Error("Invalid HTTP field name in " + section + ".");
        const auto lower = http::lowercase_token(name);
        if (!seen.insert(lower).second) throw Error("Duplicate " + section + " field " + name);
        // These settings are shared across hosts. Keep routing, framing and credentials out.
        if (lower == "host" || lower == "content-length" || lower == "transfer-encoding" ||
            lower == "authorization" || lower == "proxy-authorization" || lower == "cookie")
            throw Error("Cannot set " + name + " in " + section + " for anonymous GETs.");
        const auto& value = table.at(name);
        if (!value.is_string() || value.string().size() > http::max_header_value_bytes ||
            value.string().find_first_not_of(' ') == std::string::npos ||
            std::ranges::any_of(value.string(), [](unsigned char c) { return c < 32 || c > 126; }))
            throw Error(section + " " + name + " must be a nonblank printable ASCII string up to 16 KiB.");
        if (lower == "accept-encoding") http::validate_accept_encoding(value.string());
        result.emplace_back(name, value.string());
    }
    return result;
}

Profile parse_profile(const Table& t, const std::string& id) {
    Profile p;
    p.name = read(t, "name", id);
    p.model = read<std::string>(t, "model", "");
    p.endpoint = read<std::string>(t, "endpoint", "");
    p.api_key = read<std::string>(t, "api_key", "");
    while (p.endpoint.ends_with('/')) p.endpoint.pop_back();
    p.context = read(t, "context", 0);
    p.max_tokens = read(t, "max_tokens", 0);
    p.stream_usage = read(t, "stream_usage", false);
    p.preserve_thinking = read(t, "preserve_thinking", false);
    if (p.model.empty() || p.context < 2 || p.max_tokens < 0 || p.max_tokens >= p.context)
        throw Error(id + ": check model, context and max_tokens");
    if ((!p.endpoint.starts_with("http://") && !p.endpoint.starts_with("https://")) ||
        p.endpoint.find_first_of("@?# \r\n\t") != std::string::npos)
        throw Error(id + ": expected an HTTP or HTTPS endpoint without user info, query or fragment");
    if (p.api_key.find_first_of("\r\n\0", 0, 3) != std::string::npos)
        throw Error(id + ": api_key contains an invalid character");
    if (read<std::string>(t, "api", "openai") != "openai")
        throw Error(id + ": only OpenAI chat completions are supported");
    p.thinking = read<std::string>(t, "thinking", "");
    p.thinking_format = read<std::string>(t, "thinking_format", "");
    p.levels = names(t, "thinking_levels");
    if (!p.thinking.empty() || !p.levels.empty()) {
        if (p.thinking_format != "chat_template_kwargs" && p.thinking_format != "reasoning_effort")
            throw Error(id + ": choose a thinking_format");
        if (!p.thinking.empty() && !p.levels.empty() && std::ranges::find(p.levels, p.thinking) == p.levels.end())
            throw Error(id + ": thinking must be one of thinking_levels");
    }
    for (const auto* key : {"temperature", "top_p", "top_k", "min_p", "presence_penalty", "repetition_penalty"}) {
        if (!t.contains(key)) continue;
        if (std::string_view(key) == "top_k" && t.at(key).integer() < 0)
            throw Error(id + ": invalid top_k");
        p.sampling.emplace(key, t.at(key).number());
    }
    return p;
}
}

Settings load_settings(const std::filesystem::path& directory) {
    auto models = load_toml(directory / "models.toml");
    auto app = load_toml(directory / "settings.toml");
    Settings s;
    s.show_usage = read(app["interface"], "show_usage", true);
    s.show_timing = read(app["interface"], "show_timing", true);
    s.history.enabled = read(app["history"], "enabled", true);
    s.history.flush_interval_ms = read(app["history"], "flush_interval_ms", s.history.flush_interval_ms);
    if (s.history.flush_interval_ms < 1 || s.history.flush_interval_ms > 60000)
        throw Error("history.flush_interval_ms must be between 1 and 60000");
    const auto& tools = app["tools"];
    auto& options = s.tools;
    options.enabled = names(tools, "enabled");
    for (const auto& name : options.enabled) tool_spec(name);
    options.max_result_bytes = read(tools, "max_result_bytes", options.max_result_bytes);
    options.search_context = read(tools, "search_context", options.search_context);
    options.web_search_interval_seconds = read(tools, "web_search_interval_seconds",
                                               options.web_search_interval_seconds);
    if (options.web_search_interval_seconds < 0)
        throw Error("tools.web_search_interval_seconds must be nonnegative.");
    options.web_search_headers = web_headers(app, "web-search-headers");
    options.web_fetch_headers = web_headers(app, "web-fetch-headers");
    if (options.max_result_bytes < 512 || options.max_result_bytes > 1048576 ||
        options.search_context < 0 || options.search_context > 50)
        throw Error("Invalid tool limits in settings.toml");
    const auto& t = app["compaction"];
    auto& c = s.compaction;
    c.enabled = read(t, "enabled", c.enabled);
    c.automatic = read(t, "automatic", c.automatic);
    c.preview_auto = read(t, "preview_autocompact", c.preview_auto);
    c.recent_percent = read(t, "keep_recent_percent", c.recent_percent);
    c.trigger = read(t, "trigger_percent", c.trigger);
    c.prompt = read<std::string>(app["prompts"], "compaction", "");
    if (c.trigger < 1 || c.trigger > 100)
        throw Error("Invalid compaction trigger percentage");
    if (c.recent_percent < 0 || c.recent_percent >= 100)
        throw Error("keep_recent_percent must be between 0 and 99");
    if (c.enabled && c.automatic && c.prompt.find_first_not_of(" \t\r\n") == std::string::npos)
        throw Error("Automatic compaction requires prompts.compaction");
    s.selected = read<std::string>(models["general"], "model", "");
    for (const auto& [id, table] : models)
        if (id != "general") s.profiles.emplace(id, parse_profile(table, id));
    if (!s.profiles.contains(s.selected)) throw Error("Unknown general.model in models.toml");
    return s;
}
}
