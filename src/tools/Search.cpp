#include "tools/Search.hpp"
#include "data/Json.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace keeb::web {
namespace {
using Text = std::string_view;
constexpr Text whitespace = " \t\r\n";
constexpr Text alphabet = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
constexpr Text digits = "0123456789";
constexpr Text ellipsis = "…";
}

bool usable_url(Text url) {
    if (url.size() > 8192 || std::ranges::any_of(url, [](unsigned char c) {
            return c <= 32 || c == 127 || c == '\\' || c == '<' || c == '>' || c == '"';
        })) return false;
    const bool https = url.starts_with("https://");
    if (https) url.remove_prefix(8);
    else if (url.starts_with("http://")) url.remove_prefix(7);
    else return false;
    auto host = url.substr(0, url.find_first_of("/?#"));
    const Text port = https ? ":443" : ":80";
    if (host.ends_with(port)) host.remove_suffix(port.size());
    // Accept ordinary DNS names only. No user info, IP literals or local names.
    const auto dot = host.rfind('.');
    if (dot == Text::npos || dot + 1 == host.size() || host.size() > 253 ||
        host.substr(dot + 1).find_first_not_of(alphabet) != Text::npos) return false;
    std::string suffix(host.substr(dot + 1));
    for (auto& c : suffix) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (suffix == "localhost" || suffix == "local" || suffix == "internal") return false;
    while (!host.empty()) {
        const auto label = host.substr(0, host.find('.'));
        if (label.empty() || label.size() > 63 || label.front() == '-' || label.back() == '-') return false;
        for (char c : label)
            if (alphabet.find(c) == Text::npos && digits.find(c) == Text::npos && c != '-') return false;
        if (label.size() == host.size()) break;
        host.remove_prefix(label.size() + 1);
    }
    try { validate_utf8(url); }
    catch (const std::exception&) { return false; }
    return true;
}

std::string encoded_query(Text query) {
    if (query.find_first_not_of(whitespace) == Text::npos || query.size() > 2048)
        throw std::runtime_error("Use a nonempty query of at most 2048 bytes.");
    std::string encoded;
    constexpr Text hex = "0123456789ABCDEF";
    for (unsigned char c : query) {
        if (alphabet.find(c) != Text::npos || digits.find(c) != Text::npos ||
            Text("-._~").find(c) != Text::npos) encoded += static_cast<char>(c);
        else {
            encoded += '%';
            encoded += hex[c >> 4];
            encoded += hex[c & 15];
        }
    }
    return encoded;
}

namespace {
std::string record(const Hit& hit, std::size_t cap) {
    auto end = std::min(cap, hit.description.size());
    const bool shortened = end < hit.description.size();
    if (shortened) {
        end -= ellipsis.size();
        while (end && (static_cast<unsigned char>(hit.description[end]) & 0xc0) == 0x80) --end;
    }
    auto description = hit.description.substr(0, end);
    if (shortened) description += ellipsis;
    return Json{{"title", hit.title}, {"url", hit.url}, {"description", std::move(description)}}.dump();
}
}

std::string search_result(const std::vector<Hit>& hits, std::size_t limit) {
    constexpr std::size_t minimum = ellipsis.size(), maximum = 240;
    limit = std::min<std::size_t>(limit, 8192);
    // Reserve whole titles and URLs first, including JSON escaping. Then use
    // the largest common description cap that fits the remaining space.
    const auto header = [](std::size_t n) { return "OK results=" + std::to_string(n); };
    std::size_t used = 0;
    std::vector<const Hit*> selected;
    for (const auto& hit : hits) {
        if (hit.title.size() + hit.url.size() + used > limit) continue;
        const auto bytes = 1 + record(hit, minimum).size();
        if (header(selected.size() + 1).size() + used + bytes > limit) continue;
        used += bytes;
        selected.push_back(&hit);
        if (selected.size() == max_hits) break;
    }
    if (selected.empty() && !hits.empty())
        throw std::runtime_error("Search entry too large. Narrow the query or increase max_result_bytes.");
    auto render = [&](std::size_t cap) {
        auto result = header(selected.size());
        for (const auto* hit : selected) result += '\n' + record(*hit, cap);
        return result;
    };
    auto result = render(maximum);
    if (result.size() <= limit) return result;
    auto low = minimum, high = maximum;
    while (low + 1 < high) {
        const auto mid = (low + high) / 2;
        if (render(mid).size() <= limit) low = mid;
        else high = mid;
    }
    return render(low);
}
}
