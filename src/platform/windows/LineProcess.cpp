#include "host/LineProcess.hpp"
#include "platform/windows/Windows.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <system_error>
#include <thread>

namespace keeb {
namespace {
std::wstring quote(std::wstring_view value) {
    std::wstring result = L"\"";
    std::size_t slashes = 0;
    for (wchar_t c : value) {
        if (c == L'\\') { ++slashes; continue; }
        if (c == L'"') {
            result.append(slashes * 2 + 1, L'\\');
            result.push_back(c);
        } else {
            result.append(slashes, L'\\');
            result.push_back(c);
        }
        slashes = 0;
    }
    result.append(slashes * 2, L'\\');
    result.push_back(L'"');
    return result;
}

bool drain(HANDLE pipe, std::string& buffer, bool tail) {
    DWORD available = 0;
    if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
        if (GetLastError() == ERROR_BROKEN_PIPE) return false;
        win::failure("Check child pipe");
    }
    while (available) {
        char bytes[8192];
        DWORD count = 0;
        if (!ReadFile(pipe, bytes, std::min<DWORD>(available, sizeof bytes), &count, nullptr))
            win::failure("Read child pipe");
        buffer.append(bytes, count);
        if (tail && buffer.size() > 8192) buffer.erase(0, buffer.size() - 8192);
        if (!tail && buffer.size() > 4 * 1024 * 1024)
            throw std::runtime_error("Child message exceeded 4 MiB.");
        if (!PeekNamedPipe(pipe, nullptr, 0, nullptr, &available, nullptr)) {
            if (GetLastError() == ERROR_BROKEN_PIPE) return false;
            win::failure("Check child pipe");
        }
    }
    return true;
}
}

struct LineProcess::State {
    win::Handle input, output, error, process, job;
    std::string pending, diagnostics;
    ~State() { if (job) TerminateJobObject(job.get(), 1); }
};

LineProcess::LineProcess(const std::vector<std::string>& command) {
    if (command.empty() || command.front().empty()) throw std::runtime_error("Missing child command.");
    SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
    HANDLE in_read = nullptr, in_write = nullptr;
    if (!CreatePipe(&in_read, &in_write, &inherit, 0)) win::failure("Create child input");
    win::Handle child_in(in_read), parent_in(in_write);
    HANDLE out_read = nullptr, out_write = nullptr;
    if (!CreatePipe(&out_read, &out_write, &inherit, 0)) win::failure("Create child output");
    win::Handle parent_out(out_read), child_out(out_write);
    HANDLE err_read = nullptr, err_write = nullptr;
    if (!CreatePipe(&err_read, &err_write, &inherit, 0)) win::failure("Create child errors");
    win::Handle parent_err(err_read), child_err(err_write);
    if (!SetHandleInformation(parent_in.get(), HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(parent_out.get(), HANDLE_FLAG_INHERIT, 0) ||
        !SetHandleInformation(parent_err.get(), HANDLE_FLAG_INHERIT, 0))
        win::failure("Set child handles");
    auto state = std::make_unique<State>();
    state->job.reset(CreateJobObjectW(nullptr, nullptr));
    if (!state->job) win::failure("Create child job");
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!SetInformationJobObject(state->job.get(), JobObjectExtendedLimitInformation,
                                 &limits, sizeof limits)) win::failure("Limit child job");
    std::wstring line;
    for (const auto& arg : command) {
        if (!line.empty()) line.push_back(L' ');
        line += quote(win::wide(arg));
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    startup.dwFlags = STARTF_USESTDHANDLES;
    startup.hStdInput = child_in.get();
    startup.hStdOutput = child_out.get();
    startup.hStdError = child_err.get();
    PROCESS_INFORMATION child{};
    if (!CreateProcessW(nullptr, line.data(), nullptr, nullptr, TRUE,
                        CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child))
        throw std::system_error(static_cast<int>(GetLastError()), std::system_category(),
                                "Start " + command.front());
    state->process.reset(child.hProcess);
    win::Handle thread(child.hThread);
    if (!AssignProcessToJobObject(state->job.get(), state->process.get())) {
        TerminateProcess(state->process.get(), 1);
        win::failure("Contain child process");
    }
    if (ResumeThread(thread.get()) == DWORD(-1)) {
        TerminateJobObject(state->job.get(), 1);
        win::failure("Resume child process");
    }
    child_in.reset(); child_out.reset(); child_err.reset();
    state->input = std::move(parent_in);
    state->output = std::move(parent_out);
    state->error = std::move(parent_err);
    state_ = std::move(state);
}
LineProcess::~LineProcess() = default;
LineProcess::LineProcess(LineProcess&&) noexcept = default;
LineProcess& LineProcess::operator=(LineProcess&&) noexcept = default;

void LineProcess::send(std::string_view line) {
    std::string framed(line);
    framed.push_back('\n');
    std::size_t offset = 0;
    while (offset < framed.size()) {
        DWORD count = 0;
        if (!WriteFile(state_->input.get(), framed.data() + offset,
                       static_cast<DWORD>(std::min<std::size_t>(framed.size() - offset, 65536)),
                       &count, nullptr)) win::failure("Send child message");
        if (!count) throw std::runtime_error("Child accepted no input.");
        offset += count;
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
        auto open = drain(state_->output.get(), state_->pending, false);
        drain(state_->error.get(), state_->diagnostics, true);
        if (!open || WaitForSingleObject(state_->process.get(), 0) == WAIT_OBJECT_0) {
            drain(state_->output.get(), state_->pending, false);
            if (state_->pending.find('\n') == std::string::npos)
                throw std::runtime_error("Child closed stdout. " + errors());
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
}

std::string LineProcess::errors() const { return state_->diagnostics; }
}
