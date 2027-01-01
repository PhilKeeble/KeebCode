#include "tools/Search.hpp"
#include "tools/Html.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <charconv>
#include <stdexcept>
#include <utility>

namespace keeb::web {
namespace {
using Text = std::string_view;
using html::attribute;
using html::has_class;
using html::plain;
using html::trim;
using html::whitespace;

Text between(Text text, Text begin, Text end) {
    const auto start = text.find(begin);
    if (start == Text::npos) return {};
    text.remove_prefix(start + begin.size());
    const auto finish = text.find(end);
    return finish == Text::npos ? Text{} : text.substr(0, finish);
}

// Resolve only DuckDuckGo's own wrapper. Decode uddg once so escaped
// delimiters in the destination's query survive the trip.
std::string duckduckgo_destination(std::string href) {
    Text link = href;
    if (link.starts_with("https://")) link.remove_prefix(6);
    else if (link.starts_with("http://")) link.remove_prefix(5);
    if (link.starts_with("//duckduckgo.com/")) link.remove_prefix(Text("//duckduckgo.com").size());
    if (!link.starts_with("/l/?")) return href;
    link.remove_prefix(4);
    while (!link.empty()) {
        const auto end = link.find('&');
        auto field = link.substr(0, end);
        if (field.starts_with("uddg=")) {
            field.remove_prefix(5);
            std::string url;
            while (!field.empty()) {
                if (field.front() != '%') {
                    url += field.front();
                    field.remove_prefix(1);
                    continue;
                }
                if (field.size() < 3) return {};
                unsigned byte = 0;
                const auto next = field.data() + 3;
                const auto [after, ec] = std::from_chars(field.data() + 1, next, byte, 16);
                if (ec != std::errc{} || after != next) return {};
                url += static_cast<char>(byte);
                field.remove_prefix(3);
            }
            return url;
        }
        if (end == link.npos) break;
        link.remove_prefix(end + 1);
    }
    return {};
}

// Bing wraps destinations in /ck/a links. The u=a1 value contains an
// unpadded base64url URL. Never issue a tracking request to resolve one.
std::string bing_destination(std::string href) {
    Text link = href;
    if (link.starts_with("https://www.bing.com/ck/a?") || link.starts_with("http://www.bing.com/ck/a?") ||
        link.starts_with("/ck/a?")) {
        const auto pos = link.find("u=a1");
        if (pos == Text::npos || (link[pos - 1] != '&' && link[pos - 1] != '?')) return {};
        auto encoded = link.substr(pos + 4);
        encoded = encoded.substr(0, encoded.find('&'));
        if (encoded.ends_with("==")) encoded.remove_suffix(2);
        else if (encoded.ends_with('=')) encoded.remove_suffix(1);
        constexpr Text base64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        std::string url;
        unsigned bits = 0, count = 0;
        for (char c : encoded) {
            const auto value = base64.find(c);
            if (value == Text::npos) return {};
            bits = (bits << 6) | static_cast<unsigned>(value);
            count += 6;
            if (count >= 8) {
                count -= 8;
                url += static_cast<char>((bits >> count) & 255);
            }
        }
        if (count == 6 || (bits & ((1u << count) - 1))) return {};
        return url;
    }
    return href;
}

// Keep malformed markup from joining a broken anchor to the next card.
Text anchor_body(Text& html) {
    for (auto pos = html.find('<'); pos != html.npos; pos = html.find('<', pos + 1)) {
        const auto tag = html.substr(pos);
        if (tag.starts_with("</a>")) {
            const auto body = html.substr(0, pos);
            html.remove_prefix(pos + 4);
            return trim(body);
        }
        if (tag.starts_with("<a ") || tag.starts_with("<div") || tag.starts_with("</div")) break;
    }
    return {};
}

bool new_url(const std::vector<Hit>& hits, Text url) {
    return usable_url(url) && std::ranges::find(hits, url, &Hit::url) == hits.end();
}
}

std::optional<std::vector<Hit>> duckduckgo_hits(Text html) {
    validate_utf8(html);
    std::vector<Hit> hits;
    enum class Field { Skip, Title, Snippet };
    auto field = Field::Skip;
    bool no_results = false;
    while (!html.empty()) {
        const auto start = html.find('<');
        if (start == html.npos) break;
        const auto end = html.find('>', start + 1);
        if (end == html.npos) break;
        const auto tag = html.substr(start + 1, end - start - 1);
        html.remove_prefix(end + 1);
        const auto name = tag.substr(0, tag.find_first_of(whitespace));
        // Only structural challenge markers count. A query or a result can
        // legitimately discuss CAPTCHAs.
        if (name == "form" && attribute(tag, "id") == "challenge-form") return std::nullopt;
        if (name != "div" && name != "a") continue;
        const auto classes = attribute(tag, "class");
        if (name == "div") {
            if (has_class(classes, "anomaly-modal") || has_class(classes, "anomaly-modal__title"))
                return std::nullopt;
            if (has_class(classes, "no-results") || has_class(classes, "no-results__message") ||
                has_class(classes, "result--no-result"))
                no_results = true;
            if (!has_class(classes, "result") && !has_class(classes, "web-result")) continue;
            if (hits.size() == max_hits) break;
            field = has_class(classes, "result--ad") ? Field::Skip : Field::Title;
        } else if (field == Field::Title && has_class(classes, "result__a")) {
            field = Field::Skip;
            auto url = duckduckgo_destination(plain(attribute(tag, "href"), false));
            if (!new_url(hits, url)) continue;
            auto title = plain(anchor_body(html));
            if (title.empty()) continue;
            hits.push_back({std::move(url), std::move(title), {}});
            field = Field::Snippet;
        } else if (field == Field::Snippet && has_class(classes, "result__snippet")) {
            hits.back().description = plain(anchor_body(html));
            field = Field::Skip;
        }
    }
    if (hits.empty() && !no_results)
        throw std::runtime_error("DuckDuckGo returned no recognizable results. Try a different query.");
    return hits;
}

std::vector<Hit> bing_hits(Text html) {
    validate_utf8(html);
    std::vector<Hit> hits;
    bool no_results = false;
    while (hits.size() < max_hits) {
        const auto start = html.find("<li ");
        if (start == Text::npos) break;
        html.remove_prefix(start + 3);
        const auto end = html.find('>');
        if (end == Text::npos) break;
        const auto classes = attribute(html.substr(0, end), "class");
        html.remove_prefix(end + 1);
        if (has_class(classes, "b_no")) no_results = true;
        if (!has_class(classes, "b_algo")) continue;
        const auto block = html.substr(0, html.find("<li "));
        html.remove_prefix(block.size());
        const auto item = block.substr(0, block.find("</li>"));
        const auto heading = between(item, "<h2", "</h2>");
        const auto anchor = between(heading, "<a", "</a>");
        const auto split = anchor.find('>');
        if (split == Text::npos) continue;
        auto url = bing_destination(plain(attribute(anchor.substr(0, split), "href"), false));
        if (!new_url(hits, url)) continue;
        auto title = plain(anchor.substr(split + 1));
        if (title.empty()) continue;
        const auto snippet = between(item.substr(item.find("</h2>") + 5), "<p", "</p>");
        const auto p = snippet.find('>');
        hits.push_back({std::move(url), std::move(title), p == Text::npos ? "" : plain(snippet.substr(p + 1))});
    }
    if (hits.empty() && !no_results)
        throw std::runtime_error("Bing returned no recognizable results. Try a different query.");
    return hits;
}
}
