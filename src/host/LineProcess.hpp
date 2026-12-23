#pragma once
#include <memory>
#include <optional>
#include <stop_token>
#include <string>
#include <string_view>
#include <vector>

namespace keeb {
// A long-lived child with newline-delimited UTF-8 messages on stdin/stdout.
class LineProcess {
public:
    explicit LineProcess(const std::vector<std::string>& command);
    ~LineProcess();
    LineProcess(const LineProcess&) = delete;
    LineProcess& operator=(const LineProcess&) = delete;
    LineProcess(LineProcess&&) noexcept;
    LineProcess& operator=(LineProcess&&) noexcept;
    void send(std::string_view line);
    std::string receive(std::stop_token stop, std::optional<int> timeout_seconds = {});
    std::string errors() const;
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
