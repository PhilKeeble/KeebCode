#include "host/Files.hpp"
#include "tools/Tools.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

namespace keeb {
namespace {
namespace fs = std::filesystem;
using Error = std::runtime_error;

bool searchable(const fs::path& path) {
    static const std::unordered_set<std::string_view> extensions{
        // Sources, headers, shaders and project files.
        "c", "cc", "cpp", "cxx", "h", "hh", "hpp", "hxx", "inl", "inc", "ipp", "tpp", "ixx", "cppm",
        "m", "mm", "swift", "cu", "cuh", "asm", "s", "rs", "go", "zig", "java", "kt", "kts", "scala",
        "cs", "fs", "fsx", "vb", "dart", "ex", "exs", "erl", "hrl", "hs", "ml", "mli", "clj", "cljs",
        "js", "mjs", "cjs", "jsx", "ts", "mts", "cts", "tsx", "vue", "svelte", "html", "htm", "css",
        "scss", "sass", "less", "php", "sql", "proto", "graphql", "glsl", "hlsl", "hlsli", "metal",
        "vert", "frag", "wgsl", "sln", "csproj", "fsproj", "vcxproj", "props", "targets", "rc",
        "cmake", "mk", "gradle", "bazel", "bzl", "dockerfile", "patch", "diff",
        // Scripts, configuration, documentation and logs.
        "py", "pyi", "pyw", "rb", "pl", "pm", "lua", "r", "jl", "sh", "bash", "zsh", "fish", "ksh",
        "bat", "cmd", "ps1", "psm1", "psd1", "toml", "yaml", "yml", "ini", "conf", "cfg", "config",
        "properties", "jsonc", "md", "mdx", "markdown", "rst", "adoc", "txt", "tex", "org", "log"
    };
    // JSON and XML also store arbitrary data. Recognize project manifests
    // and configuration names without accepting every file of either kind.
    static const std::unordered_set<std::string_view> names{
        "makefile", "gnumakefile", "dockerfile", "containerfile", "jenkinsfile", "rakefile", "gemfile",
        "meson.build", "build", "workspace", "go.mod",
        "readme", "license", "copying", "changelog", "authors", "contributing", "notice", "install",
        ".gitignore", ".gitattributes", ".gitmodules", ".dockerignore", ".editorconfig", ".clang-format",
        ".clang-tidy", ".bashrc", ".zshrc", ".profile", "package.json", "tsconfig.json", "jsconfig.json",
        "settings.json", "config.json", "launch.json", "tasks.json", "extensions.json", "c_cpp_properties.json",
        "cmakepresets.json", "cmakeuserpresets.json", "appsettings.json", "global.json", "manifest.json",
        "composer.json", "deno.json", "angular.json", "pom.xml", "build.xml", "androidmanifest.xml"
    };
    const auto utf8 = path.filename().u8string();
    std::string name(utf8.begin(), utf8.end());
    for (auto& c : name) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    // CMake source templates such as Page.hpp.in keep their source type.
    if (name.ends_with(".in")) name.resize(name.size() - 3);
    if (names.contains(name) || name.ends_with(".config.json") || name.ends_with(".settings.json"))
        return true;
    const auto dot = name.rfind('.');
    if (dot == name.npos || dot + 1 == name.size()) return false;
    const std::string_view base(name.data(), dot);
    const auto suffix = std::string_view(name).substr(dot + 1);
    if (base.ends_with(".log") && suffix.find_first_not_of("0123456789") == suffix.npos) return true;
    return extensions.contains(suffix);
}

struct Candidates {
    std::vector<fs::path> paths;
    std::size_t excluded = 0;
};

Candidates files_under(const fs::path& root, bool search, std::stop_token stop,
                       const SearchObserver& progress) {
    Candidates files;
    auto add = [&](const fs::path& path) {
        if (search && !searchable(path)) ++files.excluded;
        else files.paths.push_back(path.lexically_normal());
        if (files.paths.size() > 250000) throw Error("Too many files. Choose a narrower directory.");
        if (search && progress) progress({files.paths.size() + files.excluded});
    };
    const auto status = fs::symlink_status(root);
    if (fs::is_regular_file(status)) add(root);
    else {
        if (!fs::is_directory(status)) throw Error("Missing path. Use find from the workspace root.");
        for (const auto& item : fs::recursive_directory_iterator(root)) {
            if (stop.stop_requested()) throw Error("Cancelled");
            if (!item.is_symlink() && item.is_regular_file()) add(item.path());
        }
        if (stop.stop_requested()) throw Error("Cancelled");
        std::ranges::sort(files.paths);
    }
    return files;
}

bool text_chunk(std::string_view data, std::size_t& checked, bool complete) {
    while (checked < data.size()) {
        const auto c = static_cast<unsigned char>(data[checked]);
        if (!c) return false;
        if (c < 128) { ++checked; continue; }
        // A UTF-8 sequence can straddle the probe or a later read boundary.
        if (!complete && data.size() - checked < 4) break;
        try { next_codepoint(data, checked); }
        catch (const std::exception&) { return false; }
    }
    return true;
}

std::optional<std::string> search_text(const fs::path& path, std::stop_token stop, std::uint64_t& bytes) {
    if (stop.stop_requested()) throw Error("Cancelled");
    const auto file = version(path);
    if (!file || file->size > 16 * 1024 * 1024) return {};
    const auto size = static_cast<std::size_t>(file->size);
    // Keep small sources to one open. Probe large files before allocating or
    // reading the rest. Reject the entire file even for a late binary marker.
    auto data = read_bytes(path, *file, 0, size > 64 * 1024 ? 8192 : size);
    bytes += data.size();
    std::size_t checked = 0;
    while (text_chunk(data, checked, data.size() == size)) {
        if (data.size() == size) return data;
        if (stop.stop_requested()) throw Error("Cancelled");
        data.reserve(size);
        const auto count = std::min<std::size_t>(size - data.size(), 1024 * 1024);
        data += read_bytes(path, *file, data.size(), count);
        bytes += count;
    }
    return {};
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
                   int context, std::stop_token stop, const SearchObserver& progress) {
    const auto root = tool_path(args.contains("path") ? args.at("path").string() : ".");
    const std::size_t offset = args.contains("offset") ? args.at("offset").integer() : 0;
    if (name == "list") return list_directory(root, offset, limit, stop);
    const bool find = name == "find";
    const auto& query = args.at(find ? "pattern" : "query").string();
    if (query.empty() || query.find('\n') != query.npos) throw Error("Use a nonempty single-line query or pattern.");
    auto [paths, skipped] = files_under(root, !find, stop, progress);
    std::size_t hits = 0;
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
    SearchProgress scan{0, paths.size()};
    for (const auto& path : paths) {
        if (stop.stop_requested()) throw Error("Cancelled");
        if (find) {
            if (matches(query, path.filename().string()) &&
                !add(fs::absolute(path).lexically_normal().string() + "\n")) return page();
            continue;
        }
        if (progress) progress(scan);
        auto text = search_text(path, stop, scan.bytes);
        ++scan.files;
        if (stop.stop_requested()) throw Error("Cancelled");
        if (!text) { ++skipped; continue; }
        const auto& data = *text;
        if (data.find(query) == data.npos) continue;
        const auto absolute = fs::absolute(path).lexically_normal().string();
        for (std::size_t line = 1, pos = 0; pos < data.size(); ++line) {
            if (stop.stop_requested()) throw Error("Cancelled");
            auto end = std::min(data.find('\n', pos), data.size());
            const auto match = std::string_view(data).substr(pos, end-pos).find(query);
            if (match != data.npos) {
                if (!add(absolute + ":" + std::to_string(line) + "\n" +
                         snippet(data, pos, end, line, pos + match, context, limit))) return page();
            }
            pos = end + 1;
        }
    }
    if (!find && progress) progress(scan);
    const auto report = "matches=" + std::to_string(hits) + " skipped_files=" + std::to_string(skipped);
    if (skipped) return "PARTIAL " + report + " (excluded type, binary, invalid UTF-8 or >16 MiB, use read for text)\n" + result;
    return "OK " + report + "\n" + result;
}
}
