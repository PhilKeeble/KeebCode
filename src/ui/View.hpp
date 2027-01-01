#pragma once
#include "app/Controller.hpp"
#include "host/Console.hpp"
#include "ui/Editor.hpp"
#include "ui/Mouse.hpp"
#include "ui/Selection.hpp"
#include "ui/Screen.hpp"
#include "ui/Suggestions.hpp"
#include "ui/Transcript.hpp"

namespace keeb {
enum class ShellChoice { Review, Approve, Deny, Setting };

struct QueueEdit {
    Editor saved_prompt;
    std::string error;
};

class View {
public:
    void draw(const Controller& app, const Editor& editor, const Suggestions& suggestions, Size size,
              bool remote, bool guidance, ShellChoice choice, const QueueEdit* edit);
    void animate(Size size);
    int draft_width() const { return width_; }
    void scroll(int lines);
    void select(Mouse mouse);
    std::string take_selection();
    bool clear_selection() {
        bool had_selection = selection_.active();
        selection_.clear();
        selecting_draft_ = false;
        grab_.reset();
        return had_selection;
    }
    void follow() { top_ = -1; }
    bool can_review() const { return visible_ > 0 && approval_row_.has_value(); }
    void show_command();
    void clear_history() {
        clear_selection();
        history_ = {};
        inspected_.reset();
    }
private:
    void inspect(const Controller& app, int width);
    std::size_t review_request_ = 0;
    int top_ = -1, last_page_ = 0;
    const Rows& output() const { return showing_history_ ? history_.rows() : panel_; }
    Selection selection_;
    std::optional<int> grab_;
    int drag_row_ = 0;
    bool showing_history_ = false, selecting_draft_ = false;
    int visible_ = 0, draft_top_ = 0, draft_first_ = 0, draft_height_ = 3, width_ = 0;
    Transcript history_;
    std::optional<std::size_t> inspected_;
    std::optional<std::size_t> approval_row_;
    Rows panel_, draft_;
    Screen screen_;
    std::string_view spinner_;
};
}
