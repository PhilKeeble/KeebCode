#include "ui/DiffView.hpp"
#include "ui/Palette.hpp"
#include <algorithm>
#include <charconv>

namespace keeb {
namespace {
using Text = std::string_view;

Text take_line(Text& rest) {
    const auto line = rest.substr(0, rest.find('\n'));
    rest.remove_prefix(line.size() + (line.size() < rest.size()));
    return line;
}

struct LineNumbers {
    std::uint32_t old_line = 0, new_line = 0;
};

bool hunk(Text line, LineNumbers& numbers) {
    if (!line.starts_with("@@ -")) return false;
    const auto plus = line.find(" +");
    if (plus == Text::npos) return false;
    auto number = [&](std::size_t offset, std::uint32_t& value) {
        const auto end = line.data() + line.size();
        const auto [next, error] = std::from_chars(line.data() + offset, end, value);
        return error == std::errc{} && next != end && *next == ',';
    };
    return number(4, numbers.old_line) && number(plus + 2, numbers.new_line);
}

void heading(Rows& rows, const std::string& title, Text body, int width) {
    const auto columns = append_rows(rows, title, width, palette::file, Band::Accent);
    if (!body.starts_with("@@ -")) return; // Binary, unchanged or size-only notice.
    std::size_t added = 0, removed = 0;
    while (!body.empty()) {
        auto line = take_line(body);
        added += line.starts_with('+');
        removed += line.starts_with('-');
    }
    const auto counts = "+" + std::to_string(added) + " -" + std::to_string(removed);
    if (columns + 2 + static_cast<int>(counts.size()) <= width)
        rows.back().text += "  " + counts;
    else {
        append_rows(rows, counts, width, palette::file, Band::Accent);
        if (static_cast<int>(counts.size()) > width) return;
    }
    rows.back().band = Band::FileSummary;
}

void code_line(Rows& rows, Text line, std::uint32_t number, int width) {
    const char sign = line.front();
    const auto style = sign == '+' ? palette::added : sign == '-' ? palette::removed : palette::context;
    const int gutter = std::max(3, static_cast<int>(std::to_string(number).size())) + 3;
    const auto first = rows.size();
    append_rows(rows, line.substr(1), std::max(1, width - gutter), style, Band::Accent);
    for (auto i = first; i < rows.size(); ++i) {
        rows[i].number = number;
        rows[i].gutter = static_cast<std::uint8_t>(gutter);
        rows[i].sign = sign;
    }
}
}

// Both live tools and history provide the unified text emitted by tools/Diff.cpp.
// Interpret the file headers only once. Source lines can themselves start with ++ or --.
void append_diff(Rows& rows, Text patch, int width) {
    auto body = patch;
    const auto before = take_line(body);
    const auto after = take_line(body);
    if (before == "--- /dev/null" && after.starts_with("+++ b/"))
        heading(rows, "Created file  " + std::string(after.substr(6)), body, width);
    else if (after == "+++ /dev/null" && before.starts_with("--- a/"))
        heading(rows, "Deleted file  " + std::string(before.substr(6)), body, width);
    else if (before.starts_with("--- a/") && after.starts_with("+++ b/") && before.substr(6) == after.substr(6))
        heading(rows, std::string(body == "(unchanged)" ? "Unchanged file  " : "Edited file  ") +
                      std::string(after.substr(6)), body, width);
    else {
        append_rows(rows, patch, width, palette::context, Band::Accent);
        return;
    }

    LineNumbers numbers;
    bool numbered = false;
    while (!body.empty()) {
        const auto line = take_line(body);
        if (line.starts_with("@@ ")) {
            if (hunk(line, numbers)) {
                if (numbered) append_rows(rows, "  ...", width, palette::context, Band::Accent);
                numbered = true;
                continue;
            }
            numbered = false;
        }
        if (numbered && line.starts_with('-')) code_line(rows, line, numbers.old_line++, width);
        else if (numbered && line.starts_with('+')) code_line(rows, line, numbers.new_line++, width);
        else if (numbered && line.starts_with(' ')) {
            code_line(rows, line, numbers.new_line++, width);
            ++numbers.old_line;
        } else append_rows(rows, line, width, palette::context, Band::Accent);
    }
}

std::string diff_gutter(const TextRow& row) {
    if (row.continued) return std::string(row.gutter, ' ');
    const auto number = std::to_string(row.number);
    return std::string(row.gutter - number.size() - 3, ' ') + number + ' ' + row.sign + ' ';
}

std::string diff_summary(const std::string& text) {
    const auto add = text.rfind('+');
    const auto remove = text.rfind('-');
    if (add == text.npos || remove == text.npos || remove <= add) return text;
    return text.substr(0, add) + palette::plus + text.substr(add, remove - add) +
           palette::minus + text.substr(remove);
}
}
