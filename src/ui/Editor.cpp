#include "ui/Editor.hpp"
#include "ui/Layout.hpp"

namespace keeb {
namespace {
bool continuation(unsigned char byte) { return (byte & 0xc0) == 0x80; }
}

void Editor::select_all() {
    move_to(draft.size());
    selected_ = !draft.empty();
}
void Editor::insert(std::string_view text) {
    if (text.empty()) return;
    if (selected_) {
        draft.assign(text);
        return move_to(draft.size());
    }
    draft.insert(cursor, text);
    move_to(cursor + text.size());
}
void Editor::move_to(std::size_t offset) {
    deselect();
    cursor = offset;
    preferred_column_ = -1;
}
bool Editor::vertical(int direction, int width) {
    deselect();
    if (width <= 0) return false;
    const auto before = cursor;
    const auto at = cursor_position(draft, width, cursor);
    if (preferred_column_ < 0) preferred_column_ = at.column;
    cursor = cursor_offset(draft, width, {at.row + direction, preferred_column_}, cursor);
    return cursor != before;
}
void Editor::left() {
    if (selected_) return move_to(0);
    preferred_column_ = -1;
    if (cursor) --cursor;
    while (cursor && continuation(draft[cursor])) --cursor;
}
void Editor::right() {
    if (selected_) return move_to(draft.size());
    preferred_column_ = -1;
    if (cursor < draft.size()) ++cursor;
    while (cursor < draft.size() && continuation(draft[cursor])) ++cursor;
}
void Editor::backspace() {
    if (selected_) return erase();
    auto old = cursor;
    left();
    draft.erase(cursor, old - cursor);
}
void Editor::erase() {
    if (selected_) {
        draft.clear();
        return move_to(0);
    }
    auto old = cursor;
    right();
    draft.erase(old, cursor - old);
    cursor = old;
}

std::string_view next_key(std::string_view s, bool timeout) {
    if (s.empty()) return {};
    if (s.front() == '\033') {
        if (s.size() == 1) return timeout ? s : std::string_view{};
        if (s[1] != '[' && s[1] != 'O') return s.substr(0, 2);
        // A classic mouse packet includes three bytes after CSI M.
        if (s.starts_with("\033[M")) {
            if (s.size() < 6 && !timeout) return {};
            return s.substr(0, 6);
        }
        for (std::size_t i = 2; i < s.size(); ++i)
            if (s[i] >= '@' && s[i] <= '~') return s.substr(0, i + 1);
        if (timeout || s.size() > 64) return s;
        return {};
    }
    auto c = static_cast<unsigned char>(s.front());
    std::size_t length = c < 0xc0 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
    if (s.size() < length && !timeout) return {};
    return s.substr(0, length);
}

}
