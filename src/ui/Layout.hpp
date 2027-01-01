#pragma once
#include <compare>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace keeb {
struct Cell {
    int row = 0, column = 0;
    auto operator<=>(const Cell&) const = default;
};

enum class Band { None, Heading, Body, Accent, FileSummary };

// Text is sanitized at layout time. Padding and terminal escapes are display-only.
struct TextRow {
    std::string text;
    const char* style = "";
    bool continued = false;
    Band band = Band::None;
    std::uint8_t gutter = 0;
    char sign = ' ';
    std::uint32_t number = 0;
};
using Rows = std::vector<TextRow>;

struct Layout {
    Rows rows{TextRow{}};
    int columns = 0;
    Cell cursor;
    bool clipped = false;
    // A stable row boundary for resuming an append-only stream.
    std::size_t resume_row = 0, resume_byte = 0;
};

Layout wrap(std::string_view text, int width, std::size_t cursor = std::string_view::npos,
            int row_limit = 0);
// Return the occupied columns on the final row so inline details can fit.
int append_rows(Rows& rows, std::string_view text, int width, const char* style, Band band = Band::None);
Cell cursor_position(std::string_view text, int width, std::size_t cursor);
std::size_t cursor_offset(std::string_view text, int width, Cell target, std::size_t fallback);
}
