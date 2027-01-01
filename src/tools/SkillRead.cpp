#include "tools/Tools.hpp"
#include "data/Utf8.hpp"
#include "host/Files.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
std::string read_skill_text(const Json& args, const SkillCatalog& catalog,
                            const std::filesystem::path& root, std::stop_token stop) {
    const auto name = args.at("name").string();
    // The catalog is the allowlist: only a listed name resolves to a file,
    // so the model can never supply a path or escape the skills directory.
    if (std::ranges::find(catalog.entries, name, &SkillEntry::name) == catalog.entries.end()) {
        std::string available;
        for (const auto& entry : catalog.entries) {
            if (!available.empty()) available += ", ";
            available += entry.name;
        }
        throw std::runtime_error("Unknown skill '" + name + "'." +
            (available.empty() ? "" : " Available skills: " + available + "."));
    }
    const auto path = root / (name + ".md");
    const auto file = version(path);
    std::string text;
    if (!file || !file->size || file->size > text.max_size())
        throw std::runtime_error("Skill '" + name + "' is unavailable.");
    const auto size = static_cast<std::size_t>(file->size);
    text.reserve(size);
    while (text.size() < size) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        const auto count = std::min<std::size_t>(size - text.size(), 1024 * 1024);
        text += read_bytes(path, *file, text.size(), count);
    }
    validate_utf8(text);
    // Verbatim, including frontmatter: the caller decides how to use it.
    return text;
}
}
