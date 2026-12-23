#pragma once
#include <algorithm>
#include <cstdint>

namespace keeb {
// Coordinates are relative to the first transcript row. Both endpoints must
// stay reachable even when one cell represents thousands of wrapped lines.
struct Scrollbar {
    int visible = 0, last_page = 0, top = 0;

    bool enabled() const { return visible > 1 && last_page > 0; }

    int length() const {
        if (!enabled()) return 0;
        return std::max(1, scale(visible, visible, visible + last_page));
    }
    int start() const {
        return enabled() ? scale(top, visible - length(), last_page) : 0;
    }
    bool contains(int row) const {
        return enabled() && row >= 0 && row < visible;
    }
    bool thumb(int row) const {
        return contains(row) && row >= start() && row < start() + length();
    }
    int target(int row, int grab) const {
        const int travel = visible - length();
        if (!enabled() || !travel) return top;
        return scale(std::clamp(row - grab, 0, travel), last_page, travel);
    }

private:
    static int scale(int value, int range, int total) {
        return static_cast<int>((std::int64_t(value) * range + total / 2) / total);
    }
};
}
