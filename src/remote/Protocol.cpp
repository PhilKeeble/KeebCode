#include "remote/Protocol.hpp"
#include "data/Utf8.hpp"
#include <array>
#include <charconv>
#include <map>

namespace keeb {
namespace {
using Text = std::string_view;
constexpr std::size_t header_limit = 8192, body_limit = 1024 * 1024;

std::string response(Text status, Text type, const std::string& payload) {
    return "HTTP/1.1 " + std::string(status) + "\r\nConnection: close\r\nCache-Control: no-store\r\n"
        "X-Content-Type-Options: nosniff\r\nX-Frame-Options: DENY\r\nReferrer-Policy: no-referrer\r\n"
        "Content-Security-Policy: default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; "
        "connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'\r\n"
        "Content-Type: " + std::string(type) + "; charset=utf-8\r\nContent-Length: " +
        std::to_string(payload.size()) + "\r\n\r\n" + payload;
}

bool valid_ipv4(Text address) {
    std::array<int, 4> parts{};
    for (std::size_t index = 0; index < parts.size(); ++index) {
        const auto dot = address.find('.');
        const auto number = address.substr(0, dot);
        if (number.empty() || number.size() > 3) return false;
        auto [end, error] = std::from_chars(number.data(), number.data() + number.size(), parts[index]);
        if (error != std::errc{} || end != number.data() + number.size() ||
            parts[index] < 0 || parts[index] > 255) return false;
        if (index + 1 < parts.size()) {
            if (dot == Text::npos) return false;
            address.remove_prefix(dot + 1);
        } else if (dot != Text::npos) return false;
    }
    return parts != std::array<int, 4>{};
}

bool valid_host(Text host) {
    constexpr Text port = ":8081";
    if (!host.ends_with(port)) return false;
    const auto address = host.substr(0, host.size() - port.size());
    return address == "localhost" || valid_ipv4(address);
}
}

std::string remote_rejection() {
    return response("403 Forbidden", "text/plain", "Request rejected");
}

// One request per connection. No file serving, chunked uploads, cookies or CORS.
std::string remote_reply(Text input, const RemoteListener::Handler& respond) {
    auto end = input.find("\r\n\r\n");
    if (end == Text::npos) return input.size() <= header_limit ? "" : remote_rejection();
    if (end > header_limit) return remote_rejection();
    auto body = input.substr(end + 4);
    auto lines = input.substr(0, end + 2);
    auto take = [&] {
        auto pos = lines.find("\r\n");
        auto line = lines.substr(0, pos);
        lines.remove_prefix(pos + 2);
        return line;
    };
    auto request = take();
    std::map<std::string, Text> fields;
    while (!lines.empty()) {
        auto line = take();
        auto colon = line.find(':');
        if (!colon || colon == Text::npos || fields.size() >= 80) return remote_rejection();
        std::string name(line.substr(0, colon));
        for (auto& c : name) {
            if (c <= ' ' || c >= 127) return remote_rejection();
            if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        }
        auto value = line.substr(colon + 1);
        while (!value.empty() && value.front() == ' ') value.remove_prefix(1);
        if (!fields.emplace(name, value).second) return remote_rejection();
    }
    if (!valid_host(fields["host"]) || fields.contains("transfer-encoding") ||
        fields.contains("expect")) return remote_rejection();
    if (request == "GET /remote HTTP/1.1" || request == "GET /remote.js HTTP/1.1") {
        if (!body.empty() || fields.contains("content-length")) return remote_rejection();
        bool html = request == "GET /remote HTTP/1.1";
        return response("200 OK", html ? "text/html" : "text/javascript", respond(true, html ? "html" : "js"));
    }
    if (request != "POST /remote HTTP/1.1" ||
        fields["origin"] != std::string("http://") + std::string(fields["host"]) ||
        fields["content-type"] != "application/json" || fields["x-keebcode"] != "remote") return remote_rejection();
    const auto size = fields["content-length"];
    if (size.empty()) return remote_rejection();
    std::size_t length{};
    auto [ptr, ec] = std::from_chars(size.data(), size.data() + size.size(), length);
    if (ec != std::errc{} || ptr != size.data() + size.size() || !length ||
        length > body_limit || body.size() > length) return remote_rejection();
    if (body.size() < length) return {};
    validate_utf8(body);
    return response("200 OK", "application/json", respond(false, body));
}
}
