#include "core/Skills.hpp"
#include "data/Utf8.hpp"
#include "host/Files.hpp"
#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace keeb {
namespace {
constexpr std::size_t frontmatter_cap = 16384;

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r");
    if (first == std::string_view::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
}

bool valid_name(std::string_view name) {
    if (name.empty() || !std::isalnum(static_cast<unsigned char>(name.front()))) return false;
    return std::ranges::all_of(name, [](unsigned char c) {
        return std::isalnum(c) || c == '.' || c == '_' || c == '-';
    });
}

std::optional<std::string> unquote(std::string_view value) {
    if (value.size() < 2 || (value.front() != '"' && value.front() != '\'')) return std::string(value);
    if (value.back() != value.front()) return std::nullopt;
    auto inner = value.substr(1, value.size() - 2);
    std::string result;
    for (std::size_t i = 0; i < inner.size(); ++i) {
        if (inner[i] == '\\' && i + 1 < inner.size() && (inner[i + 1] == value.front() || inner[i + 1] == '\\'))
            result += inner[++i];
        else result += inner[i];
    }
    return result;
}

// Read complete lines in small blocks. Never validate body bytes that share
// the final block with the closing delimiter, even a partial UTF-8 sequence.
std::optional<SkillEntry> parse_header(std::uint64_t size, auto read) {
    std::string buffer;
    std::size_t start = 0, bytes = 0;
    std::optional<std::string> name, description;
    while (start < size) {
        auto end = buffer.find('\n', start);
        while (end == buffer.npos && buffer.size() < size) {
            if (buffer.size() - start > frontmatter_cap - bytes) return std::nullopt;
            const auto offset = buffer.size();
            buffer += read(offset, std::min<std::uint64_t>(512, size - offset));
            end = buffer.find('\n', offset);
        }
        auto line = std::string_view(buffer).substr(start, end - start);
        if (line.ends_with('\r')) line.remove_suffix(1);
        const bool first = start == 0;
        start = end == buffer.npos ? buffer.size() : end + 1;
        if (first) {
            if (line != "---") return std::nullopt;
            continue;
        }
        bytes += line.size() + 1;
        if (bytes > frontmatter_cap) return std::nullopt;
        try { validate_utf8(line); } catch (const std::exception&) { return std::nullopt; }
        line = trim(line);
        if (line == "---") {
            if (!name || !valid_name(*name) || !description || description->empty() ||
                description->find('\0') != std::string::npos) return std::nullopt;
            return SkillEntry{std::move(*name), std::move(*description)};
        }
        if (line.empty() || line.front() == '#') continue;
        const auto colon = line.find(':');
        if (colon == std::string_view::npos || colon == 0) return std::nullopt;
        const auto key = line.substr(0, colon);
        if (!std::ranges::all_of(key, [](unsigned char c) {
            return std::isalnum(c) || c == '_' || c == '-';
        })) return std::nullopt;
        const auto raw = trim(line.substr(colon + 1));
        if (raw.empty() || raw.front() == '|' || raw.front() == '>') return std::nullopt;
        auto value = unquote(raw);
        if (!value) return std::nullopt;
        if (key == "name") {
            if (name) return std::nullopt;
            name = std::move(*value);
        } else if (key == "description") {
            if (description) return std::nullopt;
            description = std::move(*value);
        }
        // Other keys (license, etc.) are accepted and ignored.
    }
    return std::nullopt;
}
}

std::optional<SkillEntry> parse_skill_frontmatter(std::string_view text) {
    return parse_header(text.size(), [text](auto offset, auto length) { return text.substr(offset, length); });
}

SkillCatalog scan_skill_catalog(const std::filesystem::path& directory) {
    namespace fs = std::filesystem;
    SkillCatalog catalog;
    const auto root = directory / "skills";
    if (!fs::exists(root) || !fs::is_directory(fs::symlink_status(root))) return catalog;
    for (const auto& file : fs::directory_iterator(root)) {
        if (file.path().extension() != ".md" || !fs::is_regular_file(file.symlink_status())) continue;
        const auto stem = file.path().stem().string();
        std::optional<SkillEntry> entry;
        try {
            const auto current = version(file.path());
            if (current) entry = parse_header(current->size, [&](auto offset, auto length) {
                return read_bytes(file.path(), *current, offset, length);
            });
        } catch (const std::runtime_error&) {
            ++catalog.skipped;
            continue;
        }
        if (!entry || entry->name != stem ||
            std::ranges::find(catalog.entries, stem, &SkillEntry::name) != catalog.entries.end()) {
            ++catalog.skipped;
            continue;
        }
        catalog.entries.push_back(std::move(*entry));
    }
    std::ranges::sort(catalog.entries, {}, &SkillEntry::name);
    if (catalog.entries.empty()) return catalog;
    catalog.text = "Available skills:\n";
    for (const auto& entry : catalog.entries)
        catalog.text += "- " + entry.name + ": " + entry.description + "\n";
    catalog.text += "Use read_skill with the exact name when a listed skill is relevant to the task.";
    return catalog;
}
}
