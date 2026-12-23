#include "ui/Mouse.hpp"
#include <charconv>

namespace keeb {
namespace {
bool number(std::string_view& data, int& value, char separator) {
    const auto end = data.data() + data.size();
    const auto [next, error] = std::from_chars(data.data(), end, value);
    if (error != std::errc{} || value < 0 || next == end || *next != separator) return false;
    data.remove_prefix(next + 1 - data.data());
    return true;
}
}

std::optional<Mouse> mouse_event(std::string_view key) {
    int button, x, y;
    bool released = false;
    if (key.starts_with("\033[<") && (key.back() == 'M' || key.back() == 'm')) {
        const char suffix = key.back();
        released = suffix == 'm';
        key.remove_prefix(3);
        if (!number(key, button, ';') || !number(key, x, ';') ||
            !number(key, y, suffix) || !key.empty()) return {};
    } else if (key.size() == 6 && key.starts_with("\033[M")) {
        button = static_cast<unsigned char>(key[3]) - 32;
        x = static_cast<unsigned char>(key[4]) - 32;
        y = static_cast<unsigned char>(key[5]) - 32;
        released = button == 3;
    } else return {};

    if (x <= 0 || y <= 0) return {};
    if (released) return Mouse{Mouse::Release, x-1, y-1};
    switch (button) {
        case 0: return Mouse{Mouse::Press, x-1, y-1};
        case 2: return Mouse{Mouse::Right, x-1, y-1};
        case 32: return Mouse{Mouse::Drag, x-1, y-1};
        case 64: return Mouse{Mouse::WheelUp, x-1, y-1};
        case 65: return Mouse{Mouse::WheelDown, x-1, y-1};
        default: return {};
    }
}
}
