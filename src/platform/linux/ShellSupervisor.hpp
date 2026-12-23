#pragma once
namespace keeb {
struct ShellExit {
    int code;
    int background_pid;
};

// Child side of the per-call control socket. Closing the parent end cancels
// this call and its descendants, including jobs in separate process groups.
[[noreturn]] void supervise_shell(const char* line, char* const env[],
                                  int control, int output, int input) noexcept;
}
