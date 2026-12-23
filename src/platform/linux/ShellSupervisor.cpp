#include "platform/linux/ShellSupervisor.hpp"
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/signalfd.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace keeb {
namespace {
// This process is forked from a threaded program. Avoid allocation, stdio
// and application locks here. Only the supervisor owns these children.
constexpr int channel = 3;

int first_child() noexcept {
    int fd;
    do { fd = ::open("/proc/thread-self/children", O_RDONLY | O_CLOEXEC); }
    while (fd < 0 && errno == EINTR);
    if (fd < 0) return 0;
    char buffer[24];
    ssize_t size;
    do { size = ::read(fd, buffer, sizeof buffer); } while (size < 0 && errno == EINTR);
    ::close(fd);
    int pid = 0;
    for (int i = 0; i < size && buffer[i] >= '0' && buffer[i] <= '9'; ++i)
        pid = pid * 10 + buffer[i] - '0';
    return pid;
}

[[noreturn]] void stop_tree() noexcept {
    // Reparented grandchildren become direct children as each parent exits.
    while (int child = first_child()) {
        ::kill(child, SIGKILL);
        while (::waitpid(child, nullptr, 0) < 0 && errno == EINTR) {}
    }
    ::_exit(125);
}

int exit_code(int status) noexcept {
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
}

void monitor(pid_t shell, int signals) noexcept {
    int code = 0, background_error = 0;
    bool reported = false;
    for (;;) {
        int status = 0;
        auto pid = ::waitpid(-1, &status, WNOHANG);
        if (pid > 0) {
            if (pid == shell) {
                code = exit_code(status);
                shell = 0;
            } else if (!background_error) background_error = exit_code(status);
            continue;
        }
        if (pid < 0 && errno == EINTR) continue;
        if (pid < 0 && errno != ECHILD) stop_tree();
        if (!shell && !reported) {
            ShellExit result{code, pid == 0 ? first_child() : 0};
            if (::send(channel, &result, sizeof result, MSG_NOSIGNAL) != sizeof result) stop_tree();
            reported = true;
        }
        if (pid < 0) ::_exit(background_error);
        pollfd watch[]{{channel, POLLIN, 0}, {signals, POLLIN, 0}};
        if (::poll(watch, 2, -1) < 0) {
            if (errno == EINTR) continue;
            stop_tree();
        }
        if (watch[0].revents) stop_tree();
        signalfd_siginfo info;
        if (::read(signals, &info, sizeof info) < 0 && errno != EINTR) stop_tree();
    }
}
}

[[noreturn]] void supervise_shell(const char* line, char* const env[],
                                  int control, int output, int input) noexcept {
    if (::dup2(input, 0) < 0 || ::dup2(output, 1) < 0 || ::dup2(output, 2) < 0 ||
        ::dup2(control, channel) < 0 || ::fcntl(channel, F_SETFD, FD_CLOEXEC) < 0 ||
        ::syscall(SYS_close_range, 4u, ~0u, 0) < 0 ||
        ::prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0))
        ::_exit(126);
    sigset_t child, saved;
    ::sigemptyset(&child);
    ::sigaddset(&child, SIGCHLD);
    if (::sigprocmask(SIG_BLOCK, &child, &saved)) ::_exit(126);
    int signals = ::signalfd(-1, &child, SFD_CLOEXEC);
    if (signals < 0) ::_exit(126);
    auto shell = ::fork();
    if (shell < 0) ::_exit(126);
    if (!shell) {
        if (::setpgid(0, 0) || ::sigprocmask(SIG_SETMASK, &saved, nullptr)) ::_exit(126);
        ::execle("/bin/bash", "bash", "--noprofile", "--norc", "-o", "pipefail", "-c", line,
                 static_cast<char*>(nullptr), env);
        ::_exit(127);
    }
    ::close(0);
    ::close(1);
    ::close(2);
    monitor(shell, signals);
    ::_exit(125);
}
}
