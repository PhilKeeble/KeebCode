#include "host/Http.hpp"
#include "platform/windows/Windows.hpp"
#include <winhttp.h>
#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <stdexcept>

namespace keeb::http {
namespace {
constexpr std::size_t max_body = 64 * 1024 * 1024, max_error = 16 * 1024;
struct Internet {
    HINTERNET handle = nullptr;
    explicit Internet(HINTERNET value) : handle(value) {}
    ~Internet() { if (handle) WinHttpCloseHandle(handle); }
    Internet(const Internet&) = delete;
    Internet& operator=(const Internet&) = delete;
};
struct Cancellable {
    std::atomic<HINTERNET> handle;
    explicit Cancellable(HINTERNET value) : handle(value) {}
    ~Cancellable() { close(); }
    void close() {
        if (auto value = handle.exchange(nullptr)) WinHttpCloseHandle(value);
    }
    HINTERNET get() const { return handle.load(); }
};

void check(bool success, const char* action, std::stop_token stop) {
    if (success) return;
    if (stop.stop_requested()) throw std::runtime_error("Cancelled");
    win::failure(action);
}

// WinHTTP generates Accept-Encoding from the decompression flags, even when
// the caller supplies a field. Match those flags to the configured encoding.
constexpr DWORD default_compression = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
DWORD compression_flags(const std::string& value) {
    const auto encoding = lowercase_token(value);
    if (encoding == "identity") return 0;
    if (encoding == "gzip") return WINHTTP_DECOMPRESSION_FLAG_GZIP;
    if (encoding == "deflate") return WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    if (encoding == "gzip, deflate" || encoding == "gzip,deflate" ||
        encoding == "deflate, gzip" || encoding == "deflate,gzip") return default_compression;
    throw std::runtime_error("WinHTTP supports Accept-Encoding values of identity, gzip, deflate or both compression formats.");
}

void collect_headers(HINTERNET request, Response& response, std::stop_token stop) {
    DWORD status = 0, size = sizeof status;
    check(WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                              WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX),
          "Read HTTP status", stop);
    response.status = static_cast<int>(status);
    size = 0;
    if (WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                            WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, WINHTTP_NO_HEADER_INDEX) ||
        GetLastError() != ERROR_INSUFFICIENT_BUFFER || size > 1024 * 1024)
        throw std::runtime_error("Invalid HTTP response headers");
    std::wstring raw(size / sizeof(wchar_t), L'\0');
    check(WinHttpQueryHeaders(request, WINHTTP_QUERY_RAW_HEADERS_CRLF,
                              WINHTTP_HEADER_NAME_BY_INDEX, raw.data(), &size, WINHTTP_NO_HEADER_INDEX),
          "Read HTTP headers", stop);
    raw.resize(size / sizeof(wchar_t));
    auto line = raw.find(L"\r\n");
    if (line == raw.npos) throw std::runtime_error("Invalid HTTP response headers");
    for (std::size_t start = line + 2; start < raw.size();) {
        auto end = raw.find(L"\r\n", start);
        if (end == raw.npos || end == start) break;
        auto colon = raw.find(L':', start);
        if (colon == raw.npos || colon >= end || response.headers.size() >= 100)
            throw std::runtime_error("Invalid HTTP response headers");
        auto value = colon + 1;
        while (value < end && (raw[value] == L' ' || raw[value] == L'\t')) ++value;
        response.headers.emplace_back(win::utf8(std::wstring_view(raw).substr(start, colon - start)),
                                      win::utf8(std::wstring_view(raw).substr(value, end - value)));
        start = end + 2;
    }
}
}

void validate_accept_encoding(const std::string& value) {
    (void)compression_flags(value);
}

Response perform(const Request& input, std::stop_token stop, const Sink& sink) {
    if (input.method != "GET" && input.method != "POST") throw std::runtime_error("Unsupported HTTP method");
    if (!input.url.starts_with("http://") && !input.url.starts_with("https://"))
        throw std::runtime_error("Expected an HTTP or HTTPS URL");
    if (input.body.size() > std::numeric_limits<DWORD>::max())
        throw std::runtime_error("HTTP request body too large");
    auto url = win::wide(input.url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof parts;
    parts.dwHostNameLength = DWORD(-1);
    parts.dwUrlPathLength = DWORD(-1);
    parts.dwExtraInfoLength = DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &parts))
        win::failure("Parse HTTP URL");
    if (parts.nScheme != INTERNET_SCHEME_HTTP && parts.nScheme != INTERNET_SCHEME_HTTPS)
        throw std::runtime_error("Unsupported HTTP scheme");
    std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring path(parts.lpszUrlPath, parts.dwUrlPathLength);
    if (parts.dwExtraInfoLength) path.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    if (path.empty()) path = L"/";

    // Web requests supply their own User-Agent through the shared headers.
    Internet session(WinHttpOpen(input.anonymous ? nullptr : L"KeebCode/0.1", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.handle) win::failure("Open HTTP session");
    Internet connection(WinHttpConnect(session.handle, host.c_str(), parts.nPort, 0));
    if (!connection.handle) win::failure("Connect HTTP server");
    auto method = win::wide(input.method);
    Cancellable request(WinHttpOpenRequest(connection.handle, method.c_str(), path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0));
    if (!request.get()) win::failure("Create HTTP request");
    std::stop_callback cancel(stop, [&] { request.close(); });
    if (input.anonymous) {
        DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
        check(WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled),
              "Disable automatic HTTP features", stop);
        DWORD compression = default_compression;
        for (const auto& [name, value] : input.headers)
            if (lowercase_token(name) == "accept-encoding") compression = compression_flags(value);
        if (compression)
            check(WinHttpSetOption(request.get(), WINHTTP_OPTION_DECOMPRESSION, &compression, sizeof compression),
                  "Enable HTTP decompression", stop);
        check(WinHttpSetTimeouts(request.get(), 8000, 8000, 20000, 20000), "Set HTTP timeouts", stop);
    }
    for (const auto& [name, value] : input.headers) {
        validate_header(name, value);
        auto line = win::wide(name + ": " + value);
        check(WinHttpAddRequestHeaders(request.get(), line.c_str(), static_cast<DWORD>(line.size()),
                                       WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE),
              "Add HTTP header", stop);
    }
    const DWORD body_size = static_cast<DWORD>(input.body.size());
    check(WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                             body_size ? const_cast<char*>(input.body.data()) : WINHTTP_NO_REQUEST_DATA,
                             body_size, body_size, 0), "Send HTTP request", stop);
    check(WinHttpReceiveResponse(request.get(), nullptr), "Receive HTTP response", stop);
    Response response;
    collect_headers(request.get(), response, stop);
    std::size_t total = 0;
    std::string error_body;
    for (;;) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        DWORD available = 0;
        check(WinHttpQueryDataAvailable(request.get(), &available), "Wait for HTTP body", stop);
        if (!available) break;
        while (available) {
            char buffer[8192];
            DWORD count = 0;
            DWORD chunk = std::min<DWORD>(available, sizeof buffer);
            check(WinHttpReadData(request.get(), buffer, chunk, &count), "Read HTTP body", stop);
            if (!count) throw std::runtime_error("HTTP response ended early");
            if (count > max_body - total) throw std::runtime_error("HTTP response exceeds 64 MiB");
            total += count;
            available -= count;
            if (response.status >= 200 && response.status < 300) sink(response, {buffer, count});
            else error_body.append(buffer, std::min<std::size_t>(count, max_error - error_body.size()));
        }
    }
    if (response.status < 200 || response.status >= 300)
        throw StatusError(response.status, error_body, input.anonymous);
    return response;
}
}
