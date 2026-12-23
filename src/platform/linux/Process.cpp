#include "host/Process.hpp"
#include "platform/linux/Descriptor.hpp"
#include "tools/ShellOutput.hpp"
#include "platform/linux/ShellSupervisor.hpp"
#include <algorithm>
#include <chrono>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace keeb {
struct ShellProcess::State {
    Descriptor input, control;
    ShellOutput output;
    pid_t supervisor = -1;
    int background = 0;
    std::size_t bytes = 0;
    static constexpr std::size_t max_output = 4 * 1024 * 1024;

    State(Descriptor pipe, Descriptor socket)
        : input(std::move(pipe)), control(std::move(socket)) {}
    ~State() {
        if (supervisor <= 0) return;
        ::shutdown(control.get(), SHUT_RDWR);
        while (::waitpid(supervisor, nullptr, 0) < 0 && errno == EINTR) {}
    }

    // Snapshot the available bytes at shell exit. Waiting for EOF would
    // block the next tool call whenever a background job inherited stdout.
    void drain(const std::function<void(std::string_view)>& receive) {
        int pending = 0;
        if (::ioctl(input.get(), FIONREAD, &pending)) system_failure("Check shell output");
        while (pending > 0) {
            char buffer[8192];
            auto n = ::read(input.get(), buffer, std::min(pending, int(sizeof buffer)));
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) system_failure("Read shell output");
            if (!n) break;
            pending -= static_cast<int>(n);
            bytes += static_cast<std::size_t>(n);
            if (bytes > max_output) throw std::runtime_error("Output exceeded 4 MiB. Narrow the command.");
            auto text = output.plain_text(buffer, static_cast<std::size_t>(n));
            if (!text.empty()) receive(text);
        }
    }
};

ShellProcess::ShellProcess() = default;
ShellProcess::~ShellProcess() = default;
ShellProcess::ShellProcess(ShellProcess&&) noexcept = default;
ShellProcess& ShellProcess::operator=(ShellProcess&&) noexcept = default;

int ShellProcess::run(const std::string& command, std::optional<int> seconds, std::stop_token stop,
                      const std::function<void(std::string_view)>& receive) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = seconds ? Clock::now() + std::chrono::seconds(*seconds) : Clock::time_point::max();
    int pipes[2], pair[2];
    if (::pipe2(pipes, O_CLOEXEC)) system_failure("Create pipe");
    std::unique_ptr<State> state;
    {
        Descriptor input(pipes[0]), output(pipes[1]);
        if (::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, pair)) system_failure("Create shell channel");
        Descriptor parent(pair[0]), child(pair[1]);
        state = std::make_unique<State>(std::move(input), std::move(parent));
        Descriptor null(::open("/dev/null", O_RDONLY | O_CLOEXEC));
        const char* line = command.c_str();
        // Prepare the child's environment before fork. The TUI keeps its own TERM.
        char term[] = "TERM=dumb", no_color[] = "NO_COLOR=1";
        std::vector<char*> environment{term, no_color};
        for (auto entry = ::environ; *entry; ++entry) {
            std::string_view variable(*entry);
            if (!variable.starts_with("TERM=") && !variable.starts_with("NO_COLOR="))
                environment.push_back(*entry);
        }
        environment.push_back(nullptr);
        auto env = environment.data();
        state->supervisor = ::fork();
        if (state->supervisor < 0) system_failure("Start shell");
        if (!state->supervisor) supervise_shell(line, env, child.get(), output.get(), null.get());
    }
    pollfd watch[]{{state->control.get(), POLLIN, 0}, {state->input.get(), POLLIN, 0}};
    for (;;) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (seconds && Clock::now() >= deadline)
            throw std::runtime_error("timed out after " + std::to_string(*seconds) + "s.");
        if (::poll(watch, 2, 40) < 0) {
            if (errno == EINTR) continue;
            system_failure("Poll shell");
        }
        if (watch[0].revents) {
            ShellExit result{};
            if (::recv(state->control.get(), &result, sizeof result, 0) != sizeof result)
                throw std::runtime_error("Shell supervisor failed.");
            state->drain(receive);
            if (result.background_pid) {
                state->background = result.background_pid;
                active_ = std::move(state);
            }
            return result.code;
        }
        if (watch[1].revents & POLLIN) state->drain(receive);
        if (watch[1].revents & POLLHUP) watch[1].fd = -1;
    }
}

int ShellProcess::background_pid() const { return active_ ? active_->background : 0; }

std::optional<int> ShellProcess::poll_background(std::string& output) {
    int status = 0;
    auto pid = ::waitpid(active_->supervisor, &status, WNOHANG);
    if (pid < 0 && errno != EINTR) system_failure("Wait for background job");
    if (pid > 0) active_->supervisor = -1;
    active_->drain([&](std::string_view bytes) { output += bytes; });
    if (pid <= 0) return std::nullopt;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}
}
