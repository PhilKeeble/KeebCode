#pragma once

#include <functional>
#include <stop_token>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace keeb::http {
using Headers = std::vector<std::pair<std::string, std::string>>;
using Sink = std::function<void(std::string_view)>;
struct Request {
    std::string method, url;
    std::string_view body;
    Headers headers;
};
struct Response {
    int status = 0;
    Headers headers;
};

// The sink receives decoded body bytes while the request is active. It may
// throw; the platform adapter must catch exceptions before crossing C APIs.
Response perform(const Request& request, std::stop_token stop, const Sink& sink);
}
