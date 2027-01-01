#pragma once

#include <cstddef>
#include <functional>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keeb::http {
inline constexpr std::size_t max_header_value_bytes = 16 * 1024;
using Headers = std::vector<std::pair<std::string, std::string>>;

inline std::string lowercase_token(std::string text) {
    for (char& ch : text)
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + ('a' - 'A'));
    return text;
}

inline bool valid_header_name(std::string_view name) {
    constexpr std::string_view token = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                       "0123456789!#$%&'*+-.^_`|~";
    return !name.empty() && name.size() <= 256 && name.find_first_not_of(token) == name.npos;
}

inline void validate_header(std::string_view name, std::string_view value) {
    if (!valid_header_name(name) || value.size() > max_header_value_bytes ||
        value.find_first_of("\r\n\0", 0, 3) != value.npos)
        throw std::runtime_error("Invalid HTTP request header");
}

// Reject unsupported encoding overrides during settings load, before a web GET.
void validate_accept_encoding(const std::string& value);

struct Request {
    std::string method, url;
    std::string_view body;
    Headers headers;
    // Unauthenticated web GETs use bounded waits, no automatic credentials
    // or redirects, and report HTTP failures without an untrusted error page.
    bool anonymous = false;
};
struct Response {
    int status = 0;
    Headers headers;
};

// Callers can distinguish HTTP responses from transport and sink failures.
struct StatusError : std::runtime_error {
    int status;
    StatusError(int code, const std::string& body, bool anonymous)
        : std::runtime_error("HTTP " + std::to_string(code) +
              (anonymous || body.empty() ? "" : ": " + body)), status(code) {}
};

// Each chunk includes a borrowed view of the response so callers can choose
// how to consume the body before buffering it. Neither argument may escape
// the callback. Adapters must catch sink exceptions before crossing C APIs.
using Sink = std::function<void(const Response&, std::string_view)>;
Response perform(const Request& request, std::stop_token stop, const Sink& sink);
}
