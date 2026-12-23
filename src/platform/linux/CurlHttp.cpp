#include "host/Http.hpp"
#include <algorithm>
#include <charconv>
#include <cstdint>
#include <curl/curl.h>
#include <exception>
#include <limits>
#include <memory>
#include <stdexcept>

namespace keeb::http {
namespace {
constexpr std::size_t max_body = 64 * 1024 * 1024;
constexpr std::size_t max_error = 16 * 1024;

struct CurlRuntime {
    CurlRuntime() {
        if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK)
            throw std::runtime_error("Initialize HTTP transport failed");
    }
    ~CurlRuntime() { curl_global_cleanup(); }
};

void initialize() {
    static CurlRuntime runtime;
    (void)runtime;
}

template<class Value>
void option(CURL* handle, CURLoption name, Value value) {
    auto result = curl_easy_setopt(handle, name, value);
    if (result != CURLE_OK) throw std::runtime_error(std::string("Configure HTTP: ") + curl_easy_strerror(result));
}

struct Transfer {
    const Sink& sink;
    std::stop_token stop;
    Transfer(const Sink& callback, std::stop_token token) : sink(callback), stop(token) {}
    Response response;
    std::string error_body;
    std::exception_ptr callback_error;
    std::size_t bytes = 0, header_bytes = 0;
    char error[CURL_ERROR_SIZE]{};
};

void trim(std::string_view& value) {
    while (!value.empty() && (value.front() == ' ' || value.front() == '\t')) value.remove_prefix(1);
    while (!value.empty() && (value.back() == '\r' || value.back() == '\n' || value.back() == ' '))
        value.remove_suffix(1);
}

std::size_t receive_header(char* data, std::size_t size, std::size_t count, void* context) noexcept {
    auto& transfer = *static_cast<Transfer*>(context);
    try {
        if (count && size > std::numeric_limits<std::size_t>::max() / count)
            throw std::runtime_error("HTTP header exceeds limit");
        const auto length = size * count;
        if (length > 1024 * 1024 - transfer.header_bytes)
            throw std::runtime_error("HTTP header exceeds limit");
        transfer.header_bytes += length;
        std::string_view line(data, length);
        if (line.starts_with("HTTP/")) {
            auto space = line.find(' ');
            if (space == line.npos) throw std::runtime_error("Invalid HTTP status");
            line.remove_prefix(space + 1);
            auto code = line.substr(0, line.find(' '));
            trim(code);
            int status = 0;
            auto [end, error] = std::from_chars(code.data(), code.data() + code.size(), status);
            if (error != std::errc{} || end != code.data() + code.size() || status < 100 || status > 599)
                throw std::runtime_error("Invalid HTTP status");
            transfer.response = {status, {}};
            return length;
        }
        if (line == "\r\n") return length;
        auto colon = line.find(':');
        if (colon == line.npos || transfer.response.headers.size() >= 100)
            throw std::runtime_error("Invalid HTTP headers");
        auto value = line.substr(colon + 1);
        trim(value);
        transfer.response.headers.emplace_back(line.substr(0, colon), value);
        return length;
    } catch (...) {
        transfer.callback_error = std::current_exception();
        return 0;
    }
}

std::size_t receive_body(char* data, std::size_t size, std::size_t count, void* context) noexcept {
    auto& transfer = *static_cast<Transfer*>(context);
    try {
        if (count && size > std::numeric_limits<std::size_t>::max() / count)
            throw std::runtime_error("HTTP response exceeds 64 MiB");
        const auto length = size * count;
        if (transfer.stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (length > max_body - transfer.bytes) throw std::runtime_error("HTTP response exceeds 64 MiB");
        transfer.bytes += length;
        if (transfer.response.status < 200 || transfer.response.status >= 300) {
            transfer.error_body.append(data, std::min(length, max_error - transfer.error_body.size()));
        } else {
            transfer.sink({data, length});
        }
        return length;
    } catch (...) {
        transfer.callback_error = std::current_exception();
        return 0;
    }
}

void check_header(const std::string& name, const std::string& value) {
    if (name.empty() || name.size() > 256 || value.size() > 16384)
        throw std::runtime_error("Invalid HTTP request header");
    for (unsigned char ch : name)
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
              (ch >= '0' && ch <= '9') || ch == '-'))
            throw std::runtime_error("Invalid HTTP request header");
    for (unsigned char ch : value)
        if (ch == '\r' || ch == '\n' || ch == 0) throw std::runtime_error("Invalid HTTP request header");
}

struct Attached {
    CURLM* multi;
    CURL* easy;
    ~Attached() { curl_multi_remove_handle(multi, easy); }
};
}

Response perform(const Request& request, std::stop_token stop, const Sink& sink) {
    if (request.method != "GET" && request.method != "POST") throw std::runtime_error("Unsupported HTTP method");
    if (!request.url.starts_with("http://") && !request.url.starts_with("https://"))
        throw std::runtime_error("Expected an HTTP or HTTPS URL");
    initialize();
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> easy(curl_easy_init(), &curl_easy_cleanup);
    if (!easy) throw std::runtime_error("Create HTTP request failed");
    Transfer transfer{sink, stop};
    option(easy.get(), CURLOPT_URL, request.url.c_str());
    option(easy.get(), CURLOPT_ERRORBUFFER, transfer.error);
    option(easy.get(), CURLOPT_PROTOCOLS_STR, "http,https");
    option(easy.get(), CURLOPT_FOLLOWLOCATION, 0L);
    option(easy.get(), CURLOPT_NOSIGNAL, 1L);
    option(easy.get(), CURLOPT_CONNECTTIMEOUT, 8L);
    option(easy.get(), CURLOPT_ACCEPT_ENCODING, "");
    option(easy.get(), CURLOPT_HEADERFUNCTION, &receive_header);
    option(easy.get(), CURLOPT_HEADERDATA, &transfer);
    option(easy.get(), CURLOPT_WRITEFUNCTION, &receive_body);
    option(easy.get(), CURLOPT_WRITEDATA, &transfer);

    std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headers(nullptr, &curl_slist_free_all);
    for (const auto& [name, value] : request.headers) {
        check_header(name, value);
        const auto line = name + ": " + value;
        auto next = curl_slist_append(headers.get(), line.c_str());
        if (!next) throw std::bad_alloc();
        headers.release();
        headers.reset(next);
    }
    if (headers) option(easy.get(), CURLOPT_HTTPHEADER, headers.get());
    if (request.method == "POST") {
        if (request.body.size() > static_cast<std::uint64_t>(std::numeric_limits<curl_off_t>::max()))
            throw std::runtime_error("HTTP request body too large");
        option(easy.get(), CURLOPT_POST, 1L);
        option(easy.get(), CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(request.body.size()));
        option(easy.get(), CURLOPT_POSTFIELDS, request.body.empty() ? "" : request.body.data());
    }

    std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> multi(curl_multi_init(), &curl_multi_cleanup);
    if (!multi) throw std::runtime_error("Create HTTP transfer failed");
    if (curl_multi_add_handle(multi.get(), easy.get()) != CURLM_OK)
        throw std::runtime_error("Start HTTP transfer failed");
    Attached attached{multi.get(), easy.get()};
    int running = 0;
    CURLMcode result;
    do {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        result = curl_multi_perform(multi.get(), &running);
        if (result != CURLM_OK) throw std::runtime_error(std::string("HTTP transfer: ") + curl_multi_strerror(result));
        if (running) {
            int activity = 0;
            result = curl_multi_poll(multi.get(), nullptr, 0, 100, &activity);
            if (result != CURLM_OK) throw std::runtime_error(std::string("HTTP wait: ") + curl_multi_strerror(result));
        }
    } while (running);

    int pending = 0;
    CURLMsg* message = curl_multi_info_read(multi.get(), &pending);
    if (transfer.callback_error) std::rethrow_exception(transfer.callback_error);
    if (!message || message->msg != CURLMSG_DONE) throw std::runtime_error("HTTP transfer ended without a result");
    if (message->data.result != CURLE_OK)
        throw std::runtime_error(std::string("HTTP transport: ") +
            (transfer.error[0] ? transfer.error : curl_easy_strerror(message->data.result)));
    if (transfer.response.status < 200 || transfer.response.status >= 300)
        throw std::runtime_error("HTTP " + std::to_string(transfer.response.status) +
            (transfer.error_body.empty() ? "" : ": " + transfer.error_body));
    return std::move(transfer.response);
}
}
