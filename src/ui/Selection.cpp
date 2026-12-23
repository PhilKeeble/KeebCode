#include "ui/Selection.hpp"
#include "ui/Palette.hpp"
#include "data/Utf8.hpp"
#include "host/CellWidth.hpp"
#include <algorithm>

namespace keeb {
std::string_view Selection::slice(std::string_view text, int row) const {
    const auto [first, last] = std::minmax(anchor_, focus_);
    if (!active() || row < first.row || row > last.row) return {};
    if (row != first.row && row != last.row) return text;

    // Endpoints are inclusive cells. Keep both halves of wide glyphs and
    // trailing combining marks together when turning cells into byte offsets.
    int column = 0;
    auto begin = text.size();
    for (std::size_t i = 0; i < text.size();) {
        const auto start = i;
        const int width = cell_width(next_codepoint(text, i));
        if (width <= 0) continue;
        if (row == last.row && column > last.column) {
            if (begin == text.size()) return {};
            return text.substr(begin, start - begin);
        }
        column += width;
        if (begin == text.size() && (row != first.row || column > first.column)) begin = start;
    }
    return text.substr(begin);
}

std::string Selection::render(const TextRow& row, int index, bool whole) const {
    const auto part = whole ? std::string_view(row.text) : slice(row.text, index);
    if (part.empty()) return row.text;
    const auto start = static_cast<std::size_t>(part.data() - row.text.data());
    std::string line = row.text.substr(0, start);
    line += palette::highlight;
    line += part;
    line += palette::background;
    line += row.style;
    line.append(row.text, start + part.size());
    return line;
}

std::string Selection::text(std::span<const TextRow> rows) const {
    std::string result;
    if (!active()) return result;
    const auto [first, last] = std::minmax(anchor_, focus_);
    for (int i = first.row; i <= last.row && i < static_cast<int>(rows.size()); ++i) {
        if (i != first.row && !rows[i].continued) result += '\n';
        result += slice(rows[i].text, i);
    }
    return result;
}
}
