#pragma once
#include <functional>
#include <memory>
#include <optional>
#include <stop_token>
#include <string>

namespace keeb {
// Run on the tool worker, then hand any surviving job to the UI thread.
class ShellProcess {
public:
    ShellProcess();
    ~ShellProcess();
    ShellProcess(ShellProcess&&) noexcept;
    ShellProcess& operator=(ShellProcess&&) noexcept;
    int run(const std::string& command, std::optional<int> seconds, std::stop_token stop,
            const std::function<void(std::string_view)>& receive);
    int background_pid() const;
    std::optional<int> poll_background(std::string& output);
private:
    struct State;
    std::unique_ptr<State> active_;
};
}
