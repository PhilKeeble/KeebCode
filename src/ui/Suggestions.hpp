#pragma once
#include "config/Settings.hpp"
#include <string_view>
#include "core/Session.hpp"

namespace keeb {
struct Suggestion {
    std::string command;
    std::string description;
};

class Suggestions {
public:
    void refresh(std::string_view draft);
    void show_models(const Settings& settings);
    void show_skills(const std::vector<std::string>& names, std::span<const Skill> staged);
    bool picking() const { return models_ || skills_; }
    bool picking_skill() const { return skills_; }
    bool open() const { return !items_.empty(); }
    void close() { items_.clear(); selected_ = 0; models_ = skills_ = false; }
    void move(int direction);
    const auto& items() const { return items_; }
    int selected() const { return selected_; }
    const std::string& current() const { return items_.at(selected_).command; }

private:
    std::vector<Suggestion> items_;
    int selected_ = 0;
    bool models_ = false, skills_ = false;
};
}
