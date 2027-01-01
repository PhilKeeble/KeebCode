#include "ui/Layout.hpp"
#include "data/Utf8.hpp"
#include "host/CellWidth.hpp"
#include <utility>

namespace keeb {
namespace {
// Rendering and navigation must agree on where every byte lands, even when
// several keystrokes arrive between frames. Stop early for cursor lookups.
template<class Visitor>
Cell walk(std::string_view text, int width, Visitor visit, int row_limit = 0, bool* clipped = nullptr) {
    Cell at;
    for (std::size_t i = 0; i < text.size();) {
        const auto start = i;
        char32_t cp;
        try { cp = next_codepoint(text, i); }
        catch (const std::exception&) { cp = '?'; i = start + 1; }
        const bool control = cp < 32 || (cp >= 127 && cp <= 159);
        int cells = control ? 0 : cell_width(cp);
        if (cp == '\t') cells = 4;
        if (row_limit && at.row + 1 >= row_limit && (cp == '\n' || at.column + cells > width)) {
            if (clipped) *clipped = true;
            break;
        }
        if (at.column + cells > width) at = {at.row + 1, 0};
        if (!visit(start, at, cp)) return at;
        if (cp == '\n') at = {at.row + 1, 0};
        else at.column += cells;
    }
    return at;
}

Cell end_position(Cell at, int width) {
    return at.column >= width ? Cell{at.row + 1, 0} : at;
}
}

Layout wrap(std::string_view text, int width, std::size_t cursor, int row_limit) {
    Layout layout;
    const auto end = walk(text, width, [&](std::size_t offset, Cell at, char32_t cp) {
        if (at.row == static_cast<int>(layout.rows.size())) layout.rows.push_back({{}, "", true});
        // A pipe read can end in a partial UTF-8 character. Revisit the last
        // few bytes even if a temporary replacement glyph caused a soft wrap.
        if (at.column == 0 && at.row > static_cast<int>(layout.resume_row) &&
            text.size() - offset >= 4) {
            layout.resume_row = at.row;
            layout.resume_byte = offset;
        }
        if (offset == cursor) layout.cursor = at;
        // Never allow output text to execute terminal control sequences.
        if (cp == '\n') layout.rows.emplace_back();
        else if (cp == '\t') layout.rows.back().text += "    ";
        else if (cp >= 32 && (cp < 127 || cp > 159)) layout.rows.back().text += utf8(cp);
        return true;
    }, row_limit, &layout.clipped);
    layout.columns = end.column;
    if (!layout.clipped && cursor == text.size()) {
        layout.cursor = end_position(end, width);
        if (layout.cursor.row > end.row) layout.rows.push_back({{}, "", true});
    }
    return layout;
}

int append_rows(Rows& rows, std::string_view text, int width, const char* style, Band band) {
    auto layout = wrap(text, width);
    for (auto& row : layout.rows) {
        row.style = style;
        row.band = band;
        rows.push_back(std::move(row));
    }
    return layout.columns;
}

Cell cursor_position(std::string_view text, int width, std::size_t cursor) {
    const auto at = walk(text, width, [cursor](std::size_t offset, Cell, char32_t) {
        return offset != cursor;
    });
    return cursor == text.size() ? end_position(at, width) : at;
}

std::size_t cursor_offset(std::string_view text, int width, Cell target, std::size_t fallback) {
    // Short rows clamp to their last insertion point. A missing row leaves
    // the cursor where it was. Never split a wide character or a tab.
    auto result = fallback;
    const auto end = walk(text, width, [&](std::size_t offset, Cell at, char32_t) {
        if (at > target) return false;
        if (at.row == target.row) result = offset;
        return true;
    });
    const auto last = end_position(end, width);
    if (last.row == target.row && last.column <= target.column) return text.size();
    return result;
}
}
