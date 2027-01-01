#include "app/Controller.hpp"
#include "data/Utf8.hpp"
#include "host/Files.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
namespace fs = std::filesystem;

std::vector<std::string> Controller::skill_names() const {
    std::vector<std::string> names;
    const auto root = directory_ / "skills";
    if (fs::exists(root)) {
        for (const auto& file : fs::directory_iterator(root)) {
            if (file.path().extension() != ".md" || !fs::is_regular_file(file.symlink_status())) continue;
            auto name = file.path().stem().string();
            if (name.empty() || name.front() == '.' ||
                std::ranges::any_of(name, [](unsigned char c) { return c < 32 || c == 127 || c == '[' || c == ']'; }))
                continue;
            validate_utf8(name);
            if (std::ranges::find(active_skills(), name, &Skill::name) == active_skills().end())
                names.push_back(std::move(name));
        }
    }
    for (const auto& skill : staged_)
        if (std::ranges::find(names, skill.name) == names.end()) names.push_back(skill.name);
    std::ranges::sort(names);
    return names;
}

SkillCatalog Controller::load_catalog(const ToolSettings& tools) const {
    if (std::ranges::find(tools.enabled, "read_skill") == tools.enabled.end()) return {};
    return scan_skill_catalog(directory_);
}

void Controller::toggle_skill(const std::string& name) {
    auto item = std::ranges::find(staged_, name, &Skill::name);
    if (item != staged_.end()) {
        staged_.erase(item);
        return;
    }
    const auto path = directory_ / "skills" / (name + ".md");
    const auto file = version(path);
    if (!file || file->size > std::string{}.max_size()) throw std::runtime_error("Skill unavailable.");
    auto text = read_bytes(path, *file, 0, static_cast<std::size_t>(file->size));
    validate_utf8(text);
    if (text.find_first_not_of(" \t\r\n") == text.npos || text.find('\0') != text.npos)
        throw std::runtime_error("Expected a nonempty UTF-8 Markdown skill.");
    staged_.push_back({name, std::move(text)});
}
}
