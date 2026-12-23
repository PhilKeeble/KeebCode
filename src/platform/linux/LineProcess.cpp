#include "host/LineProcess.hpp"
#include "platform/linux/Descriptor.hpp"
#include <chrono>
#include <csignal>
#include <cstring>
#include <poll.h>
#include <spawn.h>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>

extern char** environ;

namespace keeb {
struct LineProcess::State {
    Descriptor input, output, error;
    pid_t pid;
    std::string pending, diagnostics;
    bool error_closed = false;

    State(Descriptor in, Descriptor out, Descriptor err, pid_t child)
        : input(std::move(in)), output(std::move(out)), error(std::move(err)), pid(child) {}
    ~State() {
        if (pid <= 0) return;
        ::kill(pid, SIGTERM);
        for (int n = 0; n < 25; ++n) {
            auto done = ::waitpid(pid, nullptr, WNOHANG);
            if (done == pid || (done < 0 && errno == ECHILD)) return;
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        ::kill(pid, SIGKILL);
        while (::waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
    }
};

LineProcess::LineProcess(const std::vector<std::string>& command) {
    if (command.empty() || command.front().empty()) throw std::runtime_error("Missing child command.");
    int in[2], out[2], err[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, in)) system_failure("Create child input");
    Descriptor parent_in(in[1]), child_in(in[0]);
    if (::pipe(out)) system_failure("Create child output");
    Descriptor parent_out(out[0]), child_out(out[1]);
    if (::pipe(err)) system_failure("Create child errors");
    Descriptor parent_err(err[0]), child_err(err[1]);
    posix_spawn_file_actions_t actions;
    int code = ::posix_spawn_file_actions_init(&actions);
    if (code) throw std::system_error(code, std::generic_category(), "Prepare child");
    auto close_actions = [&] { ::posix_spawn_file_actions_destroy(&actions); };
    code = ::posix_spawn_file_actions_adddup2(&actions, child_in.get(), STDIN_FILENO);
    if (!code) code = ::posix_spawn_file_actions_adddup2(&actions, child_out.get(), STDOUT_FILENO);
    if (!code) code = ::posix_spawn_file_actions_adddup2(&actions, child_err.get(), STDERR_FILENO);
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, parent_in.get());
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, parent_out.get());
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, parent_err.get());
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, child_in.get());
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, child_out.get());
    if (!code) code = ::posix_spawn_file_actions_addclose(&actions, child_err.get());
    if (code) {
        close_actions();
        throw std::system_error(code, std::generic_category(), "Prepare child pipes");
    }
    std::vector<char*> args;
    for (const auto& item : command) args.push_back(const_cast<char*>(item.c_str()));
    args.push_back(nullptr);
    pid_t pid = -1;
    code = ::posix_spawnp(&pid, args.front(), &actions, nullptr, args.data(), ::environ);
    close_actions();
    if (code) throw std::system_error(code, std::generic_category(), "Start " + command.front());
    state_ = std::make_unique<State>(std::move(parent_in), std::move(parent_out),
                                     std::move(parent_err), pid);
}
LineProcess::~LineProcess() = default;
LineProcess::LineProcess(LineProcess&&) noexcept = default;
LineProcess& LineProcess::operator=(LineProcess&&) noexcept = default;

void LineProcess::send(std::string_view line) {
    std::string framed(line);
    framed.push_back('\n');
    std::size_t offset = 0;
    while (offset < framed.size()) {
        auto count = ::send(state_->input.get(), framed.data() + offset,
                            framed.size() - offset, MSG_NOSIGNAL);
        if (count < 0 && errno == EINTR) continue;
        if (count < 0) system_failure("Send child message");
        offset += static_cast<std::size_t>(count);
    }
}

std::string LineProcess::receive(std::stop_token stop, std::optional<int> timeout_seconds) {
    using Clock = std::chrono::steady_clock;
    const auto deadline = timeout_seconds ? Clock::now() + std::chrono::seconds(*timeout_seconds)
                                          : Clock::time_point::max();
    for (;;) {
        if (auto end = state_->pending.find('\n'); end != std::string::npos) {
            auto line = state_->pending.substr(0, end);
            state_->pending.erase(0, end + 1);
            return line;
        }
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (Clock::now() >= deadline) throw std::runtime_error("Child response timed out. " + errors());
        pollfd watch[]{{state_->output.get(), POLLIN, 0},
                       {state_->error_closed ? -1 : state_->error.get(), POLLIN, 0}};
        if (::poll(watch, 2, 40) < 0) {
            if (errno == EINTR) continue;
            system_failure("Wait for child response");
        }
        for (int i = 0; i < 2; ++i) {
            if (!(watch[i].revents & (POLLIN | POLLHUP))) continue;
            char bytes[8192];
            auto n = ::read(watch[i].fd, bytes, sizeof bytes);
            if (n < 0 && errno == EINTR) continue;
            if (n < 0) system_failure("Read child response");
            if (!n && i == 0) throw std::runtime_error("Child closed stdout. " + errors());
            if (!n) { state_->error_closed = true; continue; }
            auto& buffer = i ? state_->diagnostics : state_->pending;
            buffer.append(bytes, static_cast<std::size_t>(n));
            if (i && buffer.size() > 8192) buffer.erase(0, buffer.size() - 8192);
            if (!i && buffer.size() > 4 * 1024 * 1024)
                throw std::runtime_error("Child message exceeded 4 MiB.");
        }
    }
}

std::string LineProcess::errors() const { return state_->diagnostics; }
}
