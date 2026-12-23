#include "ui/Screen.hpp"
#include "ui/Palette.hpp"
#include <cstdlib>

namespace keeb {
namespace {
constexpr int first = 2;

std::string position(int row, int column) {
    return "\033[" + std::to_string(row + 1) + ";" + std::to_string(column + 1) + "H";
}

// Compare the cost of moving the transcript with updating it in place.
// A new view, repeated lines or a tool changing colour may leave little to reuse.
bool can_shift(const Screen::Lines& old, const Screen::Lines& frame, int delta, int visible) {
    if (!delta || std::abs(delta) >= visible) return false;
    int saved = 0;
    for (int i = first; i < first + visible; ++i) {
        if (frame[i] == old[i]) --saved;
        if (i + delta >= first && i + delta < first + visible && frame[i] == old[i + delta])
            ++saved;
    }
    return saved > 0;
}
}

void Screen::present(Lines frame, Size size, Scrollbar bar, std::optional<Cell> cursor) {
    // Synchronized updates keep intermediate changes off screen in supporting
    // terminals. Overwrite text before erasing the suffix on every terminal.
    std::string output = "\033[?2026h\033[?25l";
    if (size != size_ || frame.size() != previous_.size()) previous_.clear();
    const int visible = bar.visible;
    const int delta = bar.top - bar_.top;
    const bool shift = !previous_.empty() && visible == bar_.visible &&
        can_shift(previous_, frame, delta, visible);
    if (shift) {
        // Insert or delete at the first transcript row. Reset margins before
        // writing anything else, so the editor and status bars never move.
        output += palette::background;
        output += "\033[3;" + std::to_string(first + visible) + "r" + position(first, 0);
        output += "\033[" + std::to_string(std::abs(delta)) + (delta > 0 ? "M" : "L");
        output += "\033[r";
    }
    for (int i = 0; i < static_cast<int>(frame.size()); ++i) {
        const bool moved = shift && i >= first && i < first + visible;
        const int from = moved ? i + delta : i;
        const bool exposed = moved && (from < first || from >= first + visible);
        const bool track = bar.contains(i - first);
        const bool old_track = bar_.contains(from - first);
        const bool repaint = previous_.empty() || exposed || previous_[from] != frame[i] ||
                             (old_track && !track);
        if (repaint) {
            output += position(i, 0);
            output += palette::background;
            output += frame[i];
            output += "\033[K";
        }
        // The scroll region moves the rightmost cell too. Repair just that
        // cell when the thumb moves relative to otherwise unchanged text.
        if (!track) continue;
        const bool thumb = bar.thumb(i - first);
        if (!repaint && old_track && bar_.thumb(from - first) == thumb) continue;
        output += position(i, size.width - 1);
        output += palette::background;
        output += thumb ? palette::lavender : palette::dim;
        output += thumb ? "┃" : "│";
    }
    if (cursor) output += position(cursor->row, cursor->column) + "\033[?25h";
    output += "\033[?2026l";
    terminal_write(output);
    previous_ = std::move(frame);
    bar_ = bar;
    size_ = size;
}

void Screen::spin(int height, std::string_view spinner) {
    std::string output = "\033" "7" + position(height - 1, 2) + palette::background + palette::rose;
    output += spinner;
    output += "\033" "8";
    terminal_write(output);
}
}
