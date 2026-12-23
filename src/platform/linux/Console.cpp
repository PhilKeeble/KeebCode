#include "host/Console.hpp"
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#include <cerrno>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace keeb {
void terminal_write(std::string_view text) {
    std::cout.write(text.data(), static_cast<std::streamsize>(text.size()));
    std::cout.flush();
}

struct Console::State {
    termios original{};
    bool closed = false;
    bool windows_input = false;
};

Console::Console() : state_(std::make_unique<State>()) {
    if (!isatty(STDOUT_FILENO) || tcgetattr(STDIN_FILENO, &state_->original) < 0)
        throw std::runtime_error("KeebCode needs an interactive terminal");
    auto raw = state_->original;
    cfmakeraw(&raw);
    if (tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw) < 0) throw std::runtime_error("Terminal setup failed");
    // Alternate screen, bracketed paste, SGR mouse reports and modified keys.
    const auto* mode = std::getenv("KEEBCODE_WIN32_INPUT");
    state_->windows_input = mode && std::string_view(mode) == "1";
    std::cout << "\033[?1049h\033[?2004h\033[?1002h\033[?1006h"
              << (state_->windows_input ? "\033[?9001h" : "\033[>1u")
              << "\033[?7l\033[2J" << std::flush;
}

Console::~Console() {
    std::cout << "\033[0m\033[?7h" << (state_->windows_input ? "\033[?9001l" : "\033[<u")
              << "\033[?1006l\033[?1002l\033[?2004l\033[?25h\033[?1049l" << std::flush;
    tcsetattr(STDIN_FILENO, TCSAFLUSH, &state_->original);
}

bool Console::closed() const { return state_->closed; }
bool Console::windows_input() const { return state_->windows_input; }

void Console::copy(std::string_view text) const {
    if (text.empty()) return;
    // OSC 52 writes through the terminal. Never request clipboard contents.
    constexpr char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output = "\033]52;c;";
    output.reserve(output.size() + 4 * ((text.size() + 2) / 3) + 1);
    while (!text.empty()) {
        const auto a = static_cast<unsigned char>(text[0]);
        const auto b = text.size() > 1 ? static_cast<unsigned char>(text[1]) : 0;
        const auto c = text.size() > 2 ? static_cast<unsigned char>(text[2]) : 0;
        output += alphabet[a >> 2];
        output += alphabet[((a & 3) << 4) | (b >> 4)];
        output += text.size() > 1 ? alphabet[((b & 15) << 2) | (c >> 6)] : '=';
        output += text.size() > 2 ? alphabet[c & 63] : '=';
        if (text.size() <= 3) break;
        text.remove_prefix(3);
    }
    std::cout << output << '\a' << std::flush;
}

Size Console::size() const {
    winsize dimensions{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &dimensions) == 0 &&
        dimensions.ws_col > 0 && dimensions.ws_row > 0)
        return {dimensions.ws_col, dimensions.ws_row};
    return {80, 24};
}

std::string Console::read(int timeout_ms) {
    pollfd event{STDIN_FILENO, POLLIN, 0};
    int ready = poll(&event, 1, timeout_ms);
    if (!ready || (ready < 0 && errno == EINTR)) return {};
    if (ready < 0) throw std::runtime_error("Terminal polling failed");
    char data[8192];
    auto count = ::read(STDIN_FILENO, data, sizeof data);
    if (count < 0 && errno == EINTR) return {};
    if (count <= 0) { state_->closed = true; return {}; }
    return std::string(data, static_cast<std::size_t>(count));
}
}
