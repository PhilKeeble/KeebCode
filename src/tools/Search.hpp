#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace keeb::web {
inline constexpr std::size_t max_hits = 10;

struct Hit {
    std::string url, title, description;
};

std::string encoded_query(std::string_view query);
bool usable_url(std::string_view url);
// Only a challenge returns nullopt. A normal no-match page returns an empty list.
std::optional<std::vector<Hit>> duckduckgo_hits(std::string_view html);
std::vector<Hit> bing_hits(std::string_view html);
std::string search_result(const std::vector<Hit>& hits, std::size_t limit);
}
