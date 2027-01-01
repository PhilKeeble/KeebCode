#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace keeb {
struct SkillEntry {
    std::string name, description;
};

// Snapshot of the skills directory taken at startup, /new, /reload and
// resume. text is the rendered catalog system message; empty when no
// skill has valid frontmatter matching its file name.
struct SkillCatalog {
    std::vector<SkillEntry> entries;
    std::string text;
    std::size_t skipped = 0;
};

// Parse only the leading --- frontmatter block. Returns name and
// description, or nullopt when the block is absent or malformed.
std::optional<SkillEntry> parse_skill_frontmatter(std::string_view text);

// Scan <directory>/skills for .md files whose frontmatter name matches
// the file stem. Invalid files are counted in skipped and excluded.
SkillCatalog scan_skill_catalog(const std::filesystem::path& directory);
}
