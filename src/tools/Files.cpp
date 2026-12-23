#include "tools/Tools.hpp"
#include "data/Utf8.hpp"
#include "host/Files.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
namespace {
using Error = std::runtime_error;
constexpr std::size_t block = 65536;

void check_text(std::string_view text) {
    if (text.find('\0') != text.npos) throw Error("Binary file. Select a UTF-8 text file.");
    try { validate_utf8(text); }
    catch (const std::exception&) { throw Error("Invalid UTF-8. Use the previous next_byte_offset or a line number."); }
}
}

std::string read_text(const Json& args, std::size_t limit, std::stop_token stop) {
    const auto path = tool_path(args.at("path").string());
    const auto file = version(path);
    if (!file) throw Error("File missing. Use find to check the path.");
    if (args.contains("start") && args.contains("byte_offset")) throw Error("Use either start or byte_offset.");
    const std::size_t start = args.contains("start") ? args.at("start").integer() : 1;
    const std::size_t offset = args.contains("byte_offset") ? args.at("byte_offset").integer() : 0;
    if (offset > file->size) throw Error("Offset exceeds " + std::to_string(file->size) + " bytes.");
    std::size_t begin = offset, line = 1;
    if (start > 1) {
        while (begin < file->size && line < start) {
            if (stop.stop_requested()) throw Error("Cancelled");
            auto data = read_bytes(path, *file, begin, std::min(block, file->size - begin));
            for (char c : data) {
                ++begin;
                if (c == '\n' && ++line == start) break;
            }
        }
        if (begin == file->size) throw Error("start is past EOF. Use an earlier line.");
    }
    if (path.string().size() + 192 > limit) throw Error("Path too long for the current result budget.");
    const auto cap = limit - path.string().size() - 160;
    auto data = read_bytes(path, *file, begin, std::min(file->size - begin, cap + 1));
    std::size_t end = std::min(cap, data.size());
    while (end && end < data.size() && (static_cast<unsigned char>(data[end]) & 0xc0) == 0x80) --end;
    if (args.contains("lines")) {
        int left = args.at("lines").integer();
        for (std::size_t i = 0; i < end; ++i)
            if (data[i] == '\n' && --left == 0) { end = i + 1; break; }
    } else if (end < data.size()) {
        const auto newline = data.rfind('\n', end - 1);
        if (newline != data.npos && newline >= end / 2) end = newline + 1;
    }
    if (!end && !data.empty()) throw Error("Invalid byte offset. Use a UTF-8 line boundary.");
    data.resize(end);
    check_text(data);
    const auto next = begin + end;
    auto status = next < file->size ? "PARTIAL next_byte_offset=" + std::to_string(next) :
                  (begin ? "OK EOF (tail only)" : "OK full file");
    status += " " + path.string() + " bytes [" + std::to_string(begin) + "," + std::to_string(next) +
              ")/" + std::to_string(file->size);
    if (!offset && !data.empty()) {
        const auto lines = std::ranges::count(data, '\n') + !data.ends_with('\n');
        status += " lines " + std::to_string(line) + "-" + std::to_string(line + lines - 1);
    }
    if (next < file->size && !data.ends_with('\n')) status += " (line continues)";
    return status + "\n" + data;
}

std::string change_text(bool edit, const Json& args, const Display& show) {
    const auto path = tool_path(args.at("path").string());
    const auto file = version(path);
    if (!file && edit) throw Error("File missing. Use write to create it.");
    std::string before;
    if (file) {
        if (file->size > 32 * 1024 * 1024) throw Error("File exceeds the 32 MiB edit limit.");
        before = read_bytes(path, *file, 0, file->size);
        check_text(before);
    }
    std::string after;
    if (edit) {
        const auto& old = args.at("old").string();
        if (old.empty()) throw Error("old must contain unique text including surrounding context.");
        const auto pos = before.find(old);
        if (pos == before.npos) throw Error("old not found. Read the target and copy exact whitespace.");
        if (before.find(old, pos+1) != before.npos) throw Error("Ambiguous old text. Include nearby unique lines.");
        after = before;
        after.replace(pos, old.size(), args.at("new").string());
    } else after = args.at("content").string();
    if (file && before == after) return "OK " + path.string() + " unchanged";
    publish(path, file, after);
    show(Kind::Diff, diff(path.string(), before, after, !file));
    return std::string("OK ") + (file ? "updated " : "created ") + path.string() + " " +
           std::to_string(after.size()) + " bytes" +
           (!after.empty() && !after.ends_with('\n') ? " (no final newline)" : "");
}
}
