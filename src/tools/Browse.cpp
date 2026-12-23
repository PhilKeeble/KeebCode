#include "host/Files.hpp"
#include "tools/Tools.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <stdexcept>
#include <string_view>

namespace keeb {
namespace {
namespace fs = std::filesystem;
using Error = std::runtime_error;

std::vector<fs::path> files_under(const fs::path& root, std::stop_token stop) {
    const auto status = fs::symlink_status(root);
    if (fs::is_regular_file(status)) return {root};
    if (!fs::is_directory(status)) throw Error("Missing path. Use find from the workspace root.");
    std::vector<fs::path> paths;
    for (const auto& item : fs::recursive_directory_iterator(root)) {
        if (stop.stop_requested()) throw Error("Cancelled");
        if (fs::is_regular_file(item.symlink_status())) paths.push_back(item.path().lexically_normal());
        if (paths.size() > 250000) throw Error("Too many files. Choose a narrower directory.");
    }
    std::ranges::sort(paths);
    return paths;
}

std::string list_directory(const fs::path& root, std::size_t offset, std::size_t limit,
                           std::stop_token stop) {
    if (!fs::is_directory(fs::symlink_status(root)))
        throw Error("Expected a directory. Omit path to list the workspace root.");
    std::vector<std::string> names;
    for (const auto& entry : fs::directory_iterator(root)) {
        if (stop.stop_requested()) throw Error("Cancelled");
        if (names.size() == 250000) throw Error("Too many entries. Use find with a pattern.");
        auto name = fs::absolute(entry.path()).lexically_normal().string();
        if (name.find_first_of("\r\n") != name.npos) name = Json(name).dump();
        if (fs::is_directory(entry.symlink_status())) name += '/';
        names.push_back(std::move(name));
    }
    if (offset > names.size()) throw Error("Offset past end. Omit offset to restart.");
    std::ranges::sort(names, [](const auto& a, const auto& b) {
        if (a.ends_with('/') != b.ends_with('/')) return a.ends_with('/');
        return a < b;
    });

    // Page by whole entries. Reserve space for the longest possible header.
    const auto total = std::to_string(names.size());
    const auto header_size = std::string_view("PARTIAL next_offset= entries=").size() + 2 * total.size();
    std::string page;
    auto next = offset;
    while (next < names.size() && header_size + page.size() + 1 + names[next].size() <= limit) {
        page += '\n';
        page += names[next++];
    }
    if (next == offset && next < names.size()) throw Error("Entry too large. Increase max_result_bytes.");
    const auto status = next == names.size() ? "OK" : "PARTIAL next_offset=" + std::to_string(next);
    return status + " entries=" + total + page;
}

bool matches(std::string_view pattern, std::string_view text) {
    std::size_t p = 0, i = 0, star = text.npos, next = 0;
    while (i < text.size()) {
        if (p < pattern.size() && pattern[p] == '*') { star = p++; next = i; }
        else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == text[i])) { ++i; ++p; }
        else if (star != text.npos) { p = star + 1; i = ++next; }
        else return false;
    }
    return pattern.find_first_not_of('*', p) == pattern.npos;
}

std::string snippet(const std::string& text, std::size_t pos, std::size_t last, std::size_t line,
                    std::size_t match, int context, std::size_t budget) {
    auto first = pos;
    for (int n = 0; n < context && first > 0; ++n) {
        first = first < 2 ? 0 : text.rfind('\n', first - 2) + 1;
        --line;
    }
    auto end = last;
    for (int n = 0; n < context && end < text.size(); ++n) {
        auto e = text.find('\n', end + 1);
        end = std::min(e, text.size());
    }
    if (end-first > budget / 2) {
        auto left = std::max(pos, match - std::min(match, budget / 8));
        auto right = std::min(last, left + budget / 2);
        while (left < match && (static_cast<unsigned char>(text[left]) & 0xc0) == 0x80) ++left;
        while (right < last && (static_cast<unsigned char>(text[right]) & 0xc0) == 0x80) ++right;
        return "[partial context, match at byte " + std::to_string(match) +
               ", use read for full lines]\n> " + text.substr(left, right-left) + "\n";
    }
    std::string result;
    do {
        auto e = std::min(text.find('\n', first), text.size());
        result += (first == pos ? "> " : "  ") + std::to_string(line++) + " " + text.substr(first, e-first) + "\n";
        first = e + 1;
    } while (first < end);
    return result;
}
}

std::string browse(const std::string& name, const Json& args, std::size_t limit,
                   int context, std::stop_token stop) {
    const auto root = tool_path(args.contains("path") ? args.at("path").string() : ".");
    const std::size_t offset = args.contains("offset") ? args.at("offset").integer() : 0;
    if (name == "list") return list_directory(root, offset, limit, stop);
    const bool find = name == "find";
    const auto& query = args.at(find ? "pattern" : "query").string();
    if (query.empty() || query.find('\n') != query.npos) throw Error("Use a nonempty single-line query or pattern.");
    std::size_t hits = 0, skipped = 0;
    std::string result;
    auto add = [&](const std::string& item) {
        if (hits < offset) { ++hits; return true; }
        if (result.size() + item.size() + 128 > limit) {
            if (result.empty()) throw Error("Result too large. Narrow path or reduce search_context.");
            return false;
        }
        result += item;
        ++hits;
        return true;
    };
    auto page = [&] {
        return "PARTIAL next_offset=" + std::to_string(hits) + " skipped_files=" + std::to_string(skipped) + "\n" + result;
    };
    for (const auto& path : files_under(root, stop)) {
        if (stop.stop_requested()) throw Error("Cancelled");
        const auto absolute = fs::absolute(path).lexically_normal().string();
        if (find) {
            if (matches(query, path.filename().string()) && !add(absolute + "\n")) return page();
            continue;
        }
        const auto file = version(path);
        if (!file || file->size > 16 * 1024 * 1024) { ++skipped; continue; }
        const auto data = read_bytes(path, *file, 0, file->size);
        if (data.find('\0') != data.npos) { ++skipped; continue; }
        if (data.find(query) == data.npos) continue;
        try { validate_utf8(data); } catch (const std::exception&) { ++skipped; continue; }
        for (std::size_t line = 1, pos = 0; pos < data.size(); ++line) {
            auto end = std::min(data.find('\n', pos), data.size());
            const auto match = std::string_view(data).substr(pos, end-pos).find(query);
            if (match != data.npos) {
                if (!add(absolute + ":" + std::to_string(line) + "\n" +
                         snippet(data, pos, end, line, pos + match, context, limit))) return page();
            }
            pos = end + 1;
        }
    }
    const auto report = "matches=" + std::to_string(hits) + " skipped_files=" + std::to_string(skipped);
    if (skipped) return "PARTIAL " + report + " (binary, invalid UTF-8 or >16 MiB, use read for text)\n" + result;
    return "OK " + report + "\n" + result;
}
}
