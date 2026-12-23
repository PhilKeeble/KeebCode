#include "tools/Tools.hpp"
#include <algorithm>

namespace keeb {
namespace {
using Lines = std::vector<std::string_view>;
Lines split(std::string_view text) {
    Lines lines;
    while (!text.empty()) {
        const auto pos = text.find('\n');
        const auto size = pos == text.npos ? text.size() : pos + 1;
        lines.push_back(text.substr(0, size));
        text.remove_prefix(size);
    }
    return lines;
}

// Resynchronize nearby changes with bounded work even for repetitive output.
std::pair<std::size_t, std::size_t> anchor(const Lines& a, const Lines& b, std::size_t i, std::size_t j) {
    for (std::size_t d = 1; d <= 32; ++d) {
        for (std::size_t x = 0; x <= d; ++x) {
            const auto y = d - x;
            if (i + x < a.size() && j + y < b.size() && a[i+x] == b[j+y])
                return {i+x, j+y};
        }
    }
    auto end_a = a.size(), end_b = b.size();
    while (end_a > i && end_b > j && a[end_a-1] == b[end_b-1]) { --end_a; --end_b; }
    return {end_a, end_b};
}
}

std::string diff(const std::string& path, std::string_view before, std::string_view after,
                 bool created, bool removed) {
    std::string result = "--- " + (created ? "/dev/null" : "a/" + path) +
                         "\n+++ " + (removed ? "/dev/null" : "b/" + path) + "\n";
    if (before == after) return result + (created || removed ? "(empty file)" : "(unchanged)");
    if (before.find('\0') != before.npos || after.find('\0') != after.npos)
        return result + "Binary change: " + std::to_string(before.size()) + " -> " +
               std::to_string(after.size()) + " bytes";
    // Retain two lines of context at each edge of a localized change.
    std::size_t base = 0, prefix = 0, prev = 0, trim = 0;
    for (;;) {
        auto newline = before.find('\n', prefix);
        if (newline == before.npos || !after.substr(prefix).starts_with(before.substr(prefix, newline+1-prefix))) break;
        trim = prev;
        prev = prefix;
        prefix = newline + 1;
        ++base;
    }
    base = base > 2 ? base - 2 : 0;
    std::size_t suffix = 0, last = 0, cut = 0;
    while (prefix + suffix < std::min(before.size(), after.size()) &&
           before[before.size()-1-suffix] == after[after.size()-1-suffix]) {
        if (before[before.size()-1-suffix] == '\n') {
            cut = last;
            last = suffix;
        }
        ++suffix;
    }
    before = before.substr(trim, before.size() - trim - cut);
    after = after.substr(trim, after.size() - trim - cut);
    if (before.size() + after.size() > 8 * 1024 * 1024)
        return result + "Large change: " + std::to_string(before.size()) + " -> " +
               std::to_string(after.size()) + " bytes in changed region";
    auto a = split(before), b = split(after);
    auto emit = [&](char sign, std::string_view line) {
        result += sign;
        result += line;
        if (!line.ends_with('\n')) result += "\n\\ No newline at end of file\n";
    };
    std::size_t i = 0, j = 0;
    while (i < a.size() || j < b.size()) {
        std::size_t same = 0;
        while (i < a.size() && j < b.size() && a[i] == b[j]) { ++i; ++j; ++same; }
        if (i == a.size() && j == b.size()) break;
        const auto pre = std::min<std::size_t>(same, 2);
        auto [ai, bj] = anchor(a, b, i, j);
        std::size_t post = 0;
        while (post < 2 && ai+post < a.size() && bj+post < b.size() && a[ai+post] == b[bj+post]) ++post;
        const auto old_count = ai-i+pre+post, new_count = bj-j+pre+post;
        result += "@@ -" + std::to_string(base+i-pre+(old_count != 0)) + "," + std::to_string(old_count) +
                  " +" + std::to_string(base+j-pre+(new_count != 0)) + "," + std::to_string(new_count) + " @@\n";
        for (auto k = i-pre; k < i; ++k) emit(' ', a[k]);
        while (i < ai) emit('-', a[i++]);
        while (j < bj) emit('+', b[j++]);
        for (std::size_t k = 0; k < post; ++k) { emit(' ', a[i++]); ++j; }
    }
    return result;
}
}
