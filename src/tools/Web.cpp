#include "tools/Web.hpp"
#include "tools/Html.hpp"
#include "tools/Search.hpp"
#include "data/Utf8.hpp"
#include "host/Http.hpp"
#include <algorithm>
#include <condition_variable>
#include <mutex>
#include <stdexcept>
#include <system_error>
#include <utility>

namespace keeb::web {
namespace {
using Error = std::runtime_error;

void wait_for_search(State& state, std::chrono::seconds interval, std::stop_token stop, const Notice& notice) {
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    if (stop.stop_requested()) throw Error("Cancelled");
    // Recompute from the actual start so /reload can shorten or extend the wait.
    const auto next = state.last_search ? *state.last_search + interval : now;
    if (now < next) {
        const auto left = std::chrono::ceil<std::chrono::seconds>(next - now);
        notice("Waiting up to " + std::to_string(left.count()) + "s before the next web search. Esc cancels.\n");
        std::mutex mutex;
        std::unique_lock lock(mutex);
        std::condition_variable_any timer;
        timer.wait_until(lock, stop, next, [] { return false; });
        if (stop.stop_requested()) throw Error("Cancelled");
    }
    // Reserve the interval at dispatch. A cancelled wait consumes no slot.
    state.last_search = Clock::now();
}

http::Response get(std::string url, http::Headers headers, std::stop_token stop, const http::Sink& sink) {
    if (stop.stop_requested()) throw Error("Cancelled");
    http::Request request{"GET", std::move(url), {}, std::move(headers), true};
    try {
        auto response = http::perform(request, stop, sink);
        if (stop.stop_requested()) throw Error("Cancelled");
        return response;
    } catch (const std::system_error& e) {
        // Native HTTP errors must not acquire the file tools' recovery hints.
        throw Error("HTTP request failed (system error " + std::to_string(e.code().value()) + ").");
    }
}

std::string search_page(std::string url, std::string_view provider, const http::Headers& headers,
                        std::stop_token stop) {
    std::string html;
    get(std::move(url), headers, stop, [&](const http::Response&, std::string_view chunk) {
        if (chunk.size() > 2 * 1024 * 1024 - html.size())
            throw Error(std::string(provider) + " response exceeds 2 MiB.");
        html.append(chunk);
    });
    return html;
}

enum class Format { Undecided, Sniff, Html, Text };

Format response_format(const http::Response& response) {
    for (const auto& [name, value] : response.headers) {
        if (http::lowercase_token(name) != "content-type") continue;
        const auto type = http::lowercase_token(value.substr(0, value.find(';')));
        const auto mime = html::trim(type);
        if (mime == "text/html" || mime == "application/xhtml+xml") return Format::Html;
        if (!mime.empty()) return Format::Text;
    }
    return Format::Sniff;
}

void check_text(std::string_view text) {
    if (text.find('\0') != text.npos) throw Error("Binary response. Choose a UTF-8 text page.");
    try { validate_utf8(text); }
    catch (const std::exception&) { throw Error("Invalid UTF-8. Use the previous next_byte_offset or another URL."); }
}

struct PageFull {};

// Non-HTML and raw responses stop downloading as soon as one page fits.
// HTML needs the complete document before offsets into its text are known.
std::string read_page(std::string url, http::Headers headers, bool raw, std::size_t start,
                      std::size_t limit, std::stop_token stop) {
    const auto is_accept = [](const auto& field) { return http::lowercase_token(field.first) == "accept"; };
    if (!raw && std::ranges::none_of(headers, is_accept))
        headers.emplace_back("Accept", "text/markdown, text/html;q=0.9, */*;q=0.1");

    auto format = raw ? Format::Text : Format::Undecided;
    std::string data, prefix;
    auto skip = start;
    auto append = [&](std::string_view chunk) {
        if (format == Format::Html) {
            if (chunk.size() > 4 * 1024 * 1024 - data.size())
                throw Error("HTML exceeds 4 MiB. Try raw=true.");
            data.append(chunk);
            return;
        }
        const auto discard = std::min(skip, chunk.size());
        skip -= discard;
        data.append(chunk.substr(discard, limit - data.size()));
        if (data.size() == limit) throw PageFull{};
    };
    auto sniff = [&] {
        format = html::looks_like_html(prefix) ? Format::Html : Format::Text;
        append(prefix);
    };
    try {
        auto response = get(std::move(url), std::move(headers), stop,
            [&](const http::Response& head, std::string_view chunk) {
                if (format == Format::Undecided) format = response_format(head);
                if (format == Format::Sniff) {
                    constexpr std::size_t probe = 512;
                    const auto count = std::min(probe - prefix.size(), chunk.size());
                    prefix.append(chunk.substr(0, count));
                    if (prefix.size() < probe) return;
                    sniff();
                    chunk.remove_prefix(count);
                }
                append(chunk);
            });
        if (format == Format::Undecided) format = response_format(response);
        if (format == Format::Sniff) sniff();
    } catch (const PageFull&) {
        // The host propagates sink exceptions after releasing the connection.
    }
    if (stop.stop_requested()) throw Error("Cancelled");
    if (format == Format::Html) {
        check_text(data);
        auto text = html::readable(data, stop);
        if (text.empty()) throw Error("No readable HTML text. Try raw=true.");
        if (start <= text.size()) return text.substr(start, limit);
    } else if (!skip) return data;
    throw Error("Offset past end. Omit byte_offset to restart.");
}
}

std::string search(State& state, const Json& args, const ToolSettings& settings,
                   std::size_t limit, std::stop_token stop, const Notice& notice) {
    const auto query = encoded_query(args.at("query").string());
    wait_for_search(state, std::chrono::seconds(settings.web_search_interval_seconds), stop, notice);
    std::string reason = "a CAPTCHA";
    try {
        const auto html = search_page("https://html.duckduckgo.com/html/?q=" + query,
                                      "DuckDuckGo", settings.web_search_headers, stop);
        if (const auto hits = duckduckgo_hits(html)) return search_result(*hits, limit);
    } catch (const http::StatusError& e) {
        if (e.status != 403 && e.status != 429) throw;
        reason = e.what();
    }
    if (stop.stop_requested()) throw Error("Cancelled");
    notice("DuckDuckGo returned " + reason + ". Trying Bing once.\n");
    const auto url = "https://www.bing.com/search?q=" + query + "&count=" + std::to_string(max_hits);
    return search_result(bing_hits(search_page(url, "Bing", settings.web_search_headers, stop)), limit);
}

void remember(Links& links, std::string_view result) {
    auto pos = result.find('\n');
    while (pos != result.npos) {
        result.remove_prefix(pos + 1);
        pos = result.find('\n');
        const auto record = Json::parse(result.substr(0, pos));
        const auto& url = record.at("url").string();
        if (usable_url(url)) links.insert(url);
    }
}

std::string fetch(const Json& args, const Links& links, http::Headers headers,
                  std::size_t limit, std::stop_token stop) {
    const auto& url = args.at("url").string();
    if (!links.contains(url)) throw Error("Use an exact URL returned by web_search in this session.");
    const std::size_t start = args.contains("byte_offset") ? args.at("byte_offset").integer() : 0;
    const bool raw = args.contains("raw") && args.at("raw").boolean();
    auto data = read_page(url.substr(0, url.find('#')), std::move(headers), raw, start, limit, stop);
    std::string status = "OK\n";
    if (data.size() + status.size() > limit) {
        const std::string prefix = "PARTIAL next_byte_offset=";
        const auto reserve = prefix.size() + std::to_string(start + data.size()).size() + 1;
        if (limit <= reserve) throw Error("Increase max_result_bytes.");
        auto end = limit - reserve;
        while (end && (static_cast<unsigned char>(data[end]) & 0xc0) == 0x80) --end;
        if (!end) throw Error("Invalid UTF-8. Use the previous next_byte_offset or another URL.");
        data.resize(end);
        status = prefix + std::to_string(start + end) + "\n";
    }
    check_text(data);
    return status + data;
}
}
