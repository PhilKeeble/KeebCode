#include "ui/Suggestions.hpp"
#include "app/Commands.hpp"
#include <algorithm>

namespace keeb {
void Suggestions::refresh(std::string_view draft) {
    close();
    if (!draft.starts_with('/') || draft.find_first_of("\r\n\t") != draft.npos) return;
    for (auto [name, description] : commands)
        if (name.starts_with(draft))
            items_.push_back({std::string(name), std::string(description)});
}

void Suggestions::show_models(const Settings& settings) {
    close();
    models_ = true;
    for (const auto& [id, profile] : settings.profiles) {
        const bool active = id == settings.selected;
        if (active) selected_ = static_cast<int>(items_.size());
        items_.push_back({id, profile.name + "   " + std::to_string(profile.context) +
                              " tokens" + (active ? "   (current)" : "")});
    }
}

void Suggestions::show_skills(const std::vector<std::string>& names, std::span<const Skill> staged) {
    close();
    for (const auto& name : names)
        items_.push_back({name, std::ranges::find(staged, name, &Skill::name) == staged.end()
            ? "Attach" : "Remove from draft"});
    skills_ = !items_.empty();
}

void Suggestions::move(int direction) {
    const int count = static_cast<int>(items_.size());
    if (count) selected_ = (selected_ + direction + count) % count;
}
}
