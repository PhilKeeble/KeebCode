#include "host/Console.hpp"
#include "platform/windows/Windows.hpp"
#include <algorithm>
#include <cstring>
#include <iostream>
#include <stdexcept>

namespace keeb {
void terminal_write(std::string_view text) {
    auto wide = win::wide(text);
    auto output = GetStdHandle(STD_OUTPUT_HANDLE);
    for (std::size_t offset = 0; offset < wide.size();) {
        auto count = std::min<std::size_t>(wide.size() - offset, 8192);
        if (offset + count < wide.size() &&
            wide[offset + count - 1] >= 0xd800 && wide[offset + count - 1] <= 0xdbff)
            --count;
        DWORD written = 0;
        if (!WriteConsoleW(output, wide.data() + offset, static_cast<DWORD>(count), &written, nullptr) ||
            !written) win::failure("Write terminal output");
        offset += written;
    }
}

struct Console::State {
    HANDLE input = GetStdHandle(STD_INPUT_HANDLE);
    HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD input_mode = 0, output_mode = 0;
    UINT input_page = 0, output_page = 0;
    bool entered = false, closed = false;

    ~State() {
        if (!entered) return;
        std::cout << "\033[0m\033[?7h\033[?9001l\033[?1006l\033[?1002l"
                     "\033[?2004l\033[?25h\033[?1049l" << std::flush;
        SetConsoleMode(input, input_mode);
        SetConsoleMode(output, output_mode);
        SetConsoleCP(input_page);
        SetConsoleOutputCP(output_page);
    }
};

Console::Console() : state_(std::make_unique<State>()) {
    auto& state = *state_;
    if (!GetConsoleMode(state.input, &state.input_mode) ||
        !GetConsoleMode(state.output, &state.output_mode))
        throw std::runtime_error("KeebCode needs an interactive Windows terminal");
    state.input_page = GetConsoleCP();
    state.output_page = GetConsoleOutputCP();
    if (!SetConsoleCP(CP_UTF8) || !SetConsoleOutputCP(CP_UTF8)) win::failure("Set console UTF-8");
    const DWORD input_mode = (state.input_mode | ENABLE_VIRTUAL_TERMINAL_INPUT |
        ENABLE_EXTENDED_FLAGS) & ~(ENABLE_PROCESSED_INPUT | ENABLE_QUICK_EDIT_MODE |
        ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
    if (!SetConsoleMode(state.input, input_mode) ||
        !SetConsoleMode(state.output, state.output_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING |
                                DISABLE_NEWLINE_AUTO_RETURN)) {
        SetConsoleMode(state.input, state.input_mode);
        SetConsoleMode(state.output, state.output_mode);
        SetConsoleCP(state.input_page);
        SetConsoleOutputCP(state.output_page);
        win::failure("Enable terminal sequences");
    }
    state.entered = true;
    std::cout << "\033[?1049h\033[?2004h\033[?1002h\033[?1006h\033[?9001h"
                 "\033[?7l\033[2J" << std::flush;
}

Console::~Console() = default;
bool Console::closed() const { return state_->closed; }
bool Console::windows_input() const { return true; }

Size Console::size() const {
    CONSOLE_SCREEN_BUFFER_INFO info{};
    if (!GetConsoleScreenBufferInfo(state_->output, &info)) return {80, 24};
    return {info.srWindow.Right - info.srWindow.Left + 1,
            info.srWindow.Bottom - info.srWindow.Top + 1};
}

std::string Console::read(int timeout_ms) {
    auto status = WaitForSingleObject(state_->input, timeout_ms < 0 ? INFINITE : DWORD(timeout_ms));
    if (status == WAIT_TIMEOUT) return {};
    if (status != WAIT_OBJECT_0) win::failure("Wait for terminal input");
    INPUT_RECORD event{};
    DWORD queued = 0;
    if (!PeekConsoleInputW(state_->input, &event, 1, &queued))
        win::failure("Inspect terminal input");
    if (!queued) return {};
    const bool modifier = event.EventType == KEY_EVENT &&
        (event.Event.KeyEvent.wVirtualKeyCode == VK_SHIFT ||
         event.Event.KeyEvent.wVirtualKeyCode == VK_CONTROL ||
         event.Event.KeyEvent.wVirtualKeyCode == VK_MENU);
    if (event.EventType != KEY_EVENT || !event.Event.KeyEvent.bKeyDown || modifier) {
        DWORD consumed = 0;
        if (!ReadConsoleInputW(state_->input, &event, 1, &consumed))
            win::failure("Discard terminal event");
        return {};
    }
    char data[8192];
    DWORD count = 0;
    if (!ReadFile(state_->input, data, sizeof data, &count, nullptr)) {
        if (GetLastError() == ERROR_BROKEN_PIPE) { state_->closed = true; return {}; }
        win::failure("Read terminal input");
    }
    if (!count) state_->closed = true;
    return {data, count};
}

void Console::copy(std::string_view text) const {
    if (text.empty()) return;
    auto wide = win::wide(text);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
    if (!memory) win::failure("Allocate clipboard text");
    auto* bytes = GlobalLock(memory);
    if (!bytes) { GlobalFree(memory); win::failure("Lock clipboard text"); }
    std::memcpy(bytes, wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
    GlobalUnlock(memory);
    if (!OpenClipboard(nullptr)) { GlobalFree(memory); win::failure("Open clipboard"); }
    if (!EmptyClipboard() || !SetClipboardData(CF_UNICODETEXT, memory)) {
        auto error = GetLastError();
        CloseClipboard();
        GlobalFree(memory);
        win::failure("Copy to clipboard", error);
    }
    CloseClipboard();
}
}
