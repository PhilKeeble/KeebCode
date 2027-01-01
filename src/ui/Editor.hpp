#pragma once

#include <string>
#include <string_view>

namespace keeb {
class Editor {
public:
    std::string draft;
    std::size_t cursor = 0;

    void select_all();
    bool selected() const { return selected_; }
    void deselect() { selected_ = false; }
    std::size_t retained_size() const { return selected_ ? 0 : draft.size(); }
    void insert(std::string_view text);
    void left();
    void right();
    void move_to(std::size_t offset);
    // False when there is no visual row in that direction.
    bool vertical(int direction, int width);
    void backspace();
    void erase();

private:
    bool selected_ = false;
    int preferred_column_ = -1;
};

// Return one complete terminal event and leave incomplete sequences buffered.
std::string_view next_key(std::string_view pending, bool timeout);
}
