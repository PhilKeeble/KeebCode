#pragma once
#include <optional>
#include <string_view>

namespace keeb {
struct Mouse {
    enum Action { Press, Drag, Release, Right, WheelUp, WheelDown };
    Action action;
    int column, row; // Zero-based terminal cells.
};

std::optional<Mouse> mouse_event(std::string_view key);
}
