#pragma once
#include "host/RemoteListener.hpp"
#include <string>
#include <string_view>

namespace keeb {
// Empty reply means the request is incomplete; all other replies are complete HTTP responses.
std::string remote_reply(std::string_view input, const RemoteListener::Handler& respond);
std::string remote_rejection();
}
