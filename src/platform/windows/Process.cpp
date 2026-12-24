#include "host/Process.hpp"
#include "platform/windows/Windows.hpp"
#include "tools/ShellOutput.hpp"
#include <algorithm>
#include <chrono>
#include <climits>
#include <stdexcept>

namespace keeb {
namespace {
std::string encoded_command(const std::string& command) {
    auto script = win::wide("$ErrorActionPreference='Stop'; $ProgressPreference='SilentlyContinue'; "
        "[Console]::OutputEncoding=[System.Text.UTF8Encoding]::new($false); "
        "$OutputEncoding=[Console]::OutputEncoding; $global:LASTEXITCODE=0; & {\n") +
        win::wide(command) +
        L"\n} | Out-String -Stream | Write-Output\nif (-not $?) { exit 1 }; exit $global:LASTEXITCODE";
    auto* bytes = reinterpret_cast<const unsigned char*>(script.data());
    const auto length = script.size() * sizeof(wchar_t);
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string result;
    result.reserve(4 * ((length + 2) / 3));
    for (std::size_t i = 0; i < length; i += 3) {
        const unsigned a = bytes[i];
        const unsigned b = i + 1 < length ? bytes[i + 1] : 0;
        const unsigned c = i + 2 < length ? bytes[i + 2] : 0;
        result += alphabet[a >> 2];
        result += alphabet[((a & 3) << 4) | (b >> 4)];
        result += i + 1 < length ? alphabet[((b & 15) << 2) | (c >> 6)] : '=';
        result += i + 2 < length ? alphabet[c & 63] : '=';
    }
    return result;
}

DWORD first_child(HANDLE job, DWORD parent) {
    struct Ids { DWORD assigned = 0, listed = 0; ULONG_PTR ids[64]{}; } ids;
    DWORD size = 0;
    if (!QueryInformationJobObject(job, JobObjectBasicProcessIdList, &ids, sizeof ids, &size))
        win::failure("Inspect background processes");
    for (DWORD i = 0; i < ids.listed; ++i)
        if (ids.ids[i] != parent) return static_cast<DWORD>(ids.ids[i]);
    return 0;
}
}

struct ShellProcess::State {
    win::Handle output, job, process, background_process;
    ShellOutput filter;
    DWORD parent_pid = 0, background = 0;
    std::size_t bytes = 0;
    ~State() { if (job) TerminateJobObject(job.get(), 1); }

    void drain(const std::function<void(std::string_view)>& receive) {
        for (;;) {
            DWORD available = 0;
            if (!PeekNamedPipe(output.get(), nullptr, 0, nullptr, &available, nullptr)) {
                if (GetLastError() == ERROR_BROKEN_PIPE) return;
                win::failure("Check shell output");
            }
            if (!available) return;
            char buffer[8192];
            DWORD count = 0;
            if (!ReadFile(output.get(), buffer, std::min<DWORD>(available, sizeof buffer),
                          &count, nullptr)) win::failure("Read shell output");
            if (!count) return;
            bytes += count;
            if (bytes > 4 * 1024 * 1024) throw std::runtime_error("Output exceeded 4 MiB. Narrow the command.");
            auto text = filter.plain_text(buffer, count);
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
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE read = nullptr, write = nullptr;
    if (!CreatePipe(&read, &write, &inherit, 0)) win::failure("Create shell pipe");
    auto state = std::make_unique<State>();
    state->output.reset(read);
    win::Handle input(CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   &inherit, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    win::Handle sender(write);
    if (!input || !SetHandleInformation(state->output.get(), HANDLE_FLAG_INHERIT, 0))
        win::failure("Set shell handles");
    state->job.reset(CreateJobObjectW(nullptr, nullptr));
    if (!state->job) win::failure("Create shell job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(state->job.get(), JobObjectExtendedLimitInformation,
                                 &limits, sizeof limits)) win::failure("Limit shell job");

    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = input.get();
    startup.hStdOutput = sender.get();
    startup.hStdError = sender.get();
    PROCESS_INFORMATION child{};
    // -EncodedCommand serializes redirected host streams as CLIXML. Keep the
    // script encoded, but decode it under -Command for console-style text.
    auto line = win::wide("powershell.exe -NoLogo -NoProfile -NonInteractive -Command \"& "
                          "([scriptblock]::Create([Text.Encoding]::Unicode.GetString("
                          "[Convert]::FromBase64String('") +
                win::wide(encoded_command(command)) + L"'))))\"";
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                         CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child))
        win::failure("Start PowerShell");
    state->process.reset(child.hProcess);
    state->parent_pid = child.dwProcessId;
    win::Handle thread(child.hThread);
    if (!AssignProcessToJobObject(state->job.get(), state->process.get())) {
        TerminateProcess(state->process.get(), 1);
        win::failure("Contain shell process");
    }
    if (ResumeThread(thread.get()) == DWORD(-1)) {
        TerminateJobObject(state->job.get(), 1);
        win::failure("Resume PowerShell");
    }
    sender.reset();
    input.reset();
    for (;;) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (seconds && Clock::now() >= deadline)
            throw std::runtime_error("timed out after " + std::to_string(*seconds) + "s.");
        auto status = WaitForSingleObject(state->process.get(), 40);
        if (status == WAIT_FAILED) win::failure("Wait for shell");
        state->drain(receive);
        if (status != WAIT_OBJECT_0) continue;
        DWORD code = 1;
        if (!GetExitCodeProcess(state->process.get(), &code)) win::failure("Read shell exit status");
        state->background = first_child(state->job.get(), state->parent_pid);
        if (state->background) {
            state->background_process.reset(OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION,
                                                         FALSE, state->background));
            if (state->background_process) active_ = std::move(state);
        }
        return static_cast<int>(code);
    }
}

int ShellProcess::background_pid() const { return active_ ? static_cast<int>(active_->background) : 0; }

std::optional<int> ShellProcess::poll_background(std::string& output) {
    if (!active_) return std::nullopt;
    active_->drain([&](std::string_view text) { output += text; });
    auto status = WaitForSingleObject(active_->background_process.get(), 0);
    if (status == WAIT_TIMEOUT) return std::nullopt;
    if (status != WAIT_OBJECT_0) win::failure("Wait for background process");
    DWORD code = 1;
    if (!GetExitCodeProcess(active_->background_process.get(), &code))
        win::failure("Read background exit status");
    active_.reset();
    return static_cast<int>(code);
}
}
