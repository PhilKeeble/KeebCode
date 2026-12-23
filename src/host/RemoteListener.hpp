#pragma once
#include <functional>
#include <memory>
#include <string>

namespace keeb {
// All connections are nonblocking. The UI thread alone runs the callback.
class RemoteListener {
public:
    RemoteListener();
    ~RemoteListener();
    RemoteListener(const RemoteListener&) = delete;
    RemoteListener& operator=(const RemoteListener&) = delete;
    using Handler = std::function<std::string(bool page, std::string_view body)>;
    void pump(const Handler& respond);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
