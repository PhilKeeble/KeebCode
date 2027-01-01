#include "ui/View.hpp"
#include "ui/DiffView.hpp"
#include "ui/Palette.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>

namespace keeb {
namespace {
using Lines = std::vector<std::string>;
using Text = std::string_view;
using namespace palette;

Text spinner_frame() {
    static constexpr Text frames[] = {"⠋", "⠙", "⠹", "⠸", "⠼", "⠴", "⠦", "⠧", "⠇", "⠏"};
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
    return frames[(ms / 100) % std::size(frames)];
}

// The outside labels have two cells of padding. Measure the configurable
// right label in terminal cells before adding colour or centering the middle.
class Bar {
public:
    Bar(int columns, Text left, Text right)
        : width_(columns - 4), left_(wrap(left, width_, Text::npos, 1)),
          right_(wrap(right, width_ - left_.columns - 1, Text::npos, 1)) {}

    int middle_width() const {
        const int edge = std::max(left_.columns, right_.columns);
        return std::max(0, width_ - 2 * (edge + 1));
    }

    std::string render(const char* accent, Text middle = {}, const char* middle_color = muted) const {
        const int length = static_cast<int>(middle.size());
        int used = left_.columns;
        std::string line = std::string(accent) + "  " + left_.rows.front().text;
        if (length && length <= middle_width()) {
            const int start = (width_ - length) / 2;
            line.append(start - used, ' ');
            line += middle_color;
            line += middle;
            used = start + length;
        }
        line.append(width_ - right_.columns - used, ' ');
        return line + lavender + right_.rows.front().text;
    }

private:
    int width_;
    Layout left_, right_;
};

std::string header(const Controller& app, int columns, bool remote) {
    const auto& profile = app.settings().current();
    Bar bar(columns, remote ? "KeebCode  REMOTE" : "KeebCode", profile.name.empty() ? profile.model : profile.name);
    if (app.loop_detected()) return bar.render(lavender, "Loop Detected", red);
    if (app.approval_row()) return bar.render(lavender, "Waiting for approval", rose);
    if (app.waiting_question()) return bar.render(lavender, "Awaiting your answer   Esc cancels");
    if (!app.busy()) return bar.render(lavender);
    const Text progress = app.compacting() ? "Compacting   Esc cancels" :
                          app.executing() ? "Running   Esc cancels" :
                          app.preparing_tool() ? "Preparing tool   Esc cancels" : "Streaming   Esc cancels";
    return bar.render(lavender, !app.queue_edit() && bar.middle_width() >= static_cast<int>(progress.size()) ? progress :
                                progress.substr(0, progress.find(' ')));
}

struct QueuePanel {
    Lines lines;
    int edit_row = 0, edit_height = 0;
};

// Reserve a bounded part of the screen outside the transcript scroll region.
// Keep the newest entries visible until the user moves up to an older one.
QueuePanel queue_panel(const Controller& app, const QueueEdit* edit, const Editor& editor,
                       int editor_rows, int width, int limit, bool can_edit) {
    QueuePanel panel;
    const auto messages = app.queue();
    if (messages.empty() || limit < 1) return panel;
    const int count = static_cast<int>(messages.size());
    const int selected = edit ? static_cast<int>(*app.queue_edit()) : -1;
    if (limit == 1 && !edit) {
        auto line = wrap(messages.back(), width - 9, Text::npos, 1);
        if (line.clipped) line.rows.front().text += "…";
        panel.lines.push_back(std::string(queued) + "  Queued  " + muted + line.rows.front().text);
        return panel;
    }
    if (limit > 1) {
        std::string label = "Queued";
        if (edit) {
            label = "Editing " + std::to_string(selected + 1) + "/" + std::to_string(count);
            if (editor.draft.empty()) label += app.delivery_deferred() && count > 1
                ? "    Enter remove and send rest" : "    Enter remove";
            else label += app.busy() ? "    Enter save" : "    Enter send";
            label += app.delivery_deferred() ? "    Esc send original" : "    Esc discard edits";
        } else {
            if (count > 1) label += " (" + std::to_string(count) + ")";
            if (can_edit) label += "    Up to edit";
        }
        panel.lines.push_back(std::string(queued) + "  " + wrap(label, width, Text::npos, 1).rows.front().text);
        --limit;
    }
    if (edit) panel.edit_height = std::min({editor_rows, limit, 3});
    const int slots = limit - panel.edit_height + (edit ? 1 : 0);
    const int first = std::max(0, std::min(count - slots, edit ? selected : count - 1));
    const int end = std::min(count, first + slots);
    int extra = slots - (end - first);
    for (int i = first; i < end; ++i) {
        if (i == selected) {
            panel.edit_row = static_cast<int>(panel.lines.size());
            panel.lines.resize(panel.lines.size() + panel.edit_height);
            continue;
        }
        auto preview = wrap(messages[i], width - 1, Text::npos, 1 + extra);
        if (preview.clipped) preview.rows.back().text += "…";
        extra -= static_cast<int>(preview.rows.size()) - 1;
        for (std::size_t line = 0; line < preview.rows.size(); ++line)
            panel.lines.push_back(std::string(muted) + (line ? "    " : "  · ") + preview.rows[line].text);
    }
    return panel;
}

void footer(Lines& frame, const Controller& app, int columns, const std::string& rule, Text spinner) {
    const auto& effort = app.settings().current().thinking;
    std::string level = effort.empty() ? "auto" : effort;
    std::string mode = app.reviewing() ? "Compaction" : app.waiting_question() ? "Question" : app.mode_name();
    if (!spinner.empty()) mode = std::string(spinner) + " " +
        (app.compacting() ? "Compacting" : columns < 24 ? app.mode_name() : app.activity_name());
    if (app.zword_active()) mode += " + Zword";
    else if (!app.approvals_enabled()) mode += "  Shell auto";
    if (app.web_active()) mode += " + Web";
    if (columns >= 26 + static_cast<int>(level.size())) level = "Thinking " + level;
    Bar bar(columns, mode, level);
    // Borrow the separator row on narrow screens rather than overlapping labels.
    if (app.settings().show_usage && bar.middle_width() < 34) {
        const auto line = app.status(columns - 4).substr(0, columns - 2);
        frame.push_back(std::string(muted) + std::string((columns - line.size()) / 2, ' ') + line);
        frame.push_back(bar.render(rose));
    } else {
        frame.push_back(rule);
        frame.push_back(bar.render(rose, app.status(bar.middle_width())));
    }
}

}

void View::animate(Size size) {
    if (spinner_.empty()) return;
    const auto next = spinner_frame();
    if (spinner_ == next) return;
    // No deltas this frame. Touch only the spinner cell and restore the draft cursor.
    spinner_ = next;
    screen_.spin(size.height, spinner_);
}

void View::select(Mouse mouse) {
    if (visible_ <= 0) return;
    const bool press = mouse.action == Mouse::Press;
    const auto& bar = screen_.scrollbar();
    const int track_row = mouse.row - 2;
    if (press) {
        clear_selection();
        if (mouse.column == screen_.scrollbar_column() && bar.contains(track_row)) {
            const bool thumb = bar.thumb(track_row);
            grab_ = thumb ? track_row - bar.start() : bar.length() / 2;
            // Grabbing the handle must not round the current position to
            // the nearest track cell until the pointer actually moves.
            drag_row_ = thumb ? track_row : -1;
        } else selecting_draft_ = !draft_.empty() && mouse.row >= draft_top_ && mouse.row < draft_top_ + draft_height_;
    }
    if (grab_) {
        if (drag_row_ != track_row) {
            top_ = bar.target(track_row, *grab_);
            if (top_ == bar.last_page) follow();
        }
        drag_row_ = track_row;
        if (mouse.action == Mouse::Release) grab_.reset();
        return;
    }
    const auto& rows = selecting_draft_ ? draft_ : output();
    const int offset = selecting_draft_ ? draft_top_ : 2;
    const int height = selecting_draft_ ? draft_height_ : visible_;
    const int top = selecting_draft_ ? draft_first_ : (top_ < 0 ? last_page_ : top_);
    if (rows.empty()) return;
    const int relative = mouse.row - offset;
    const int last = static_cast<int>(rows.size()) - 1;
    if (press && (relative < 0 || relative >= height || top + relative > last)) return;
    const int row = std::min(last, top + std::clamp(relative, 0, height-1));
    const int left = selecting_draft_ ? 4 : 2 + rows[row].gutter;
    const Cell cell{row, std::max(0, mouse.column - left)};
    if (press) selection_.press(cell);
    else selection_.extend(cell);
    if (mouse.action == Mouse::Release) selection_.release();
}

std::string View::take_selection() {
    auto text = selection_.text(selecting_draft_ ? draft_ : output());
    clear_selection();
    return text;
}

void View::scroll(int lines) {
    top_ = std::clamp((top_ < 0 ? last_page_ : top_) + lines, 0, last_page_);
    if (top_ == last_page_) follow();
}

void View::show_command() {
    clear_selection();
    top_ = std::min(last_page_, static_cast<int>(history_.tool_start().value_or(0)));
}

void View::inspect(const Controller& app, int width) {
    // A serialized request can span millions of bytes. Its number changes
    // once per generation, and changing history or width resets the cache.
    const auto& browser = app.browser();
    const auto number = browser ? static_cast<std::size_t>(browser->request) : app.request_number();
    if (inspected_ == number) return;
    inspected_ = number;
    panel_.clear();
    if (!browser && app.request().empty()) {
        for (const auto& file : app.instructions()) {
            auto label = file.name + "   /   System message   /   Esc to close";
            panel_.push_back({wrap(label, width, Text::npos, 1).rows.front().text, lavender});
            append_info(panel_, file.text, width);
        }
    }
    if (!browser) {
        for (const auto& skill : app.staged()) {
            auto label = "[" + skill.name + "]  ~" + std::to_string(message_tokens(skill.text)) +
                " tokens   /   Esc to close";
            panel_.push_back({wrap(label, width, Text::npos, 1).rows.front().text, lavender});
            append_info(panel_, skill.text, width);
        }
    }
    if (panel_.empty()) {
        const auto& request = browser ? browser->body : app.request();
        if (!browser) panel_.push_back({"Latest request   /   Esc to close", lavender});
        append_info(panel_, request.empty() ? Text("No request yet.") : Text(request), width);
    }
}

void View::draw(const Controller& app, const Editor& editor, const Suggestions& suggestions, Size size,
                bool remote, bool guidance, ShellChoice choice, const QueueEdit* edit) {
    const auto review = app.reviewing() ? app.request_number() : 0;
    if (review != review_request_) {
        review_request_ = review;
        clear_history();
        follow();
    }
    spinner_ = {};
    if (size.width < 20 || size.height < 10) {
        clear_selection();
        visible_ = 0;
        screen_ = {};
        std::cout << background << ink << "\033[2J\033[HResize terminal" << std::flush;
        return;
    }
    const int width = size.width - 5;
    const auto approval = app.approval_row();
    const bool rewrap = width != width_;
    if (rewrap) clear_history();
    width_ = width;
    const auto& browser = app.browser();
    const bool listing = browser && !browser->view;
    const bool inspecting = browser ? !browser->body.empty() : app.inspecting();
    const auto& question = app.waiting_question();
    const bool chat = !browser && !review && !approval && !question && !inspecting;
    const int menu_limit = app.queue().empty() ? size.height - 9 : std::max(1, size.height - 11);
    const int menu = chat ? std::min(static_cast<int>(suggestions.items().size()), menu_limit) : 0;
    auto draft_layout = wrap(editor.draft, width, editor.cursor);
    Rows question_rows;
    int question_height = 0;
    if (question && !browser && !review) {
        question_rows = wrap(*question, width).rows;
        question_height = std::min(static_cast<int>(question_rows.size()), std::max(1, size.height - 10));
    }
    draft_height_ = question ? std::min(std::max(3, static_cast<int>(draft_layout.rows.size())),
                                     size.height - 7 - question_height) : 3;
    const int available = size.height - 5 - menu - question_height - draft_height_;
    if (!chat) edit = nullptr;
    auto panel = queue_panel(app, edit, editor, static_cast<int>(draft_layout.rows.size()), width,
        listing || inspecting ? 0 : std::min({6, size.height / 4, available - 1}), chat && !menu);
    const int visible = available - static_cast<int>(panel.lines.size());
    const bool reveal = approval && (approval != approval_row_ || rewrap || visible != visible_);
    if (approval_row_ && !approval) follow();
    approval_row_ = approval;
    auto safe = [&](Text s) { return wrap(s, width, Text::npos, 1).rows.front().text; };
    visible_ = visible;
    if (!inspecting) {
        panel_.clear();
        inspected_.reset();
    }
    showing_history_ = !listing && !inspecting && !app.transcript().empty();
    if (listing) {
        int start = std::max(0, browser->selected - visible + 1);
        for (int i = start; i < std::min(start + visible, int(browser->items.size())); ++i) {
            bool selected = i == browser->selected;
            panel_.push_back({(selected ? "> " : "  ") + safe(browser->items[i].label), selected ? rose : muted});
        }
        if (browser->items.empty()) panel_.push_back({"No saved sessions.", muted});
    } else if (inspecting) {
        inspect(app, width);
    } else if (!showing_history_) {
        panel_.push_back({"Start a conversation.   /help", muted});
    } else {
        history_.update(app.transcript(), width, app.previews());
    }
    const auto& rows = output();
    last_page_ = std::max(0, static_cast<int>(rows.size()) - visible);
    if (reveal) show_command();
    if (approval) top_ = std::clamp(top_ < 0 ? last_page_ : top_, 0, last_page_);
    else if (top_ >= last_page_) follow();
    int top = top_ < 0 ? last_page_ : top_;
    // Leave the last cell for erase-to-end with terminal autowrap disabled.
    const auto rule = std::string(dim) + std::string(size.width - 1, '-');
    std::string title = header(app, size.width, remote);
    if (review) {
        const auto state = app.busy() ? "Generating" : app.summary_ready() ? "Review summary" : "Needs retry";
        title = Bar(size.width, "Compaction", state).render(lavender);
    } else if (browser) {
        auto right = listing ? "Project sessions   UTC" : browser->view->state.at("model").string();
        title = Bar(size.width, remote ? "History  REMOTE" : "History", right).render(lavender);
    }
    auto activity = app.activity_status(size.width - 4);
    if (approval) {
        activity = "Shell command";
        if (last_page_ > top) activity += "  " + std::to_string(last_page_ - top) + " lines below";
        if (width >= int(activity.size()) + 20) activity += "    PgUp/PgDn scroll";
        if (width >= int(activity.size()) + 16) activity += "    Home command";
        if (width >= int(activity.size()) + 14) activity += "    End latest";
    }
    Lines frame{std::move(title), activity.empty() ? rule :
        std::string(rose) + "  " + safe(activity)};
    for (int i = top; i < top + visible; ++i) {
        if (i >= static_cast<int>(rows.size())) { frame.emplace_back(); continue; }
        const auto& row = rows[i];
        if (row.text.empty() && row.band == Band::None) { frame.emplace_back(); continue; }
        std::string line = std::string(row.style) + "  ";
        if (row.gutter) line += diff_gutter(row);
        if (row.band == Band::FileSummary && (selecting_draft_ || !selection_.active()))
            line += diff_summary(row.text);
        else line += selecting_draft_ ? row.text : selection_.render(row, i);
        frame.push_back(std::move(line));
    }
    const int queue_top = static_cast<int>(frame.size());
    for (auto& line : panel.lines) frame.push_back(std::move(line));
    const int start = std::max(0, suggestions.selected() - menu + 1);
    for (int i = start; i < start + menu; ++i) {
        const auto& item = suggestions.items()[i];
        const bool selected = i == suggestions.selected();
        auto label = item.command;
        label.resize(std::max<std::size_t>(label.size() + 2, 13), ' ');
        frame.push_back(std::string(selected ? rose : muted) + (selected ? "  > " : "    ") +
                        safe(label + item.description));
    }
    const bool setting = choice == ShellChoice::Setting;
    if (edit && !edit->error.empty()) {
        frame.push_back(std::string(red) + "  " + safe(edit->error));
    } else if (edit && panel.lines.size() == 1) {
        frame.push_back(std::string(queued) + "  " + safe(app.delivery_deferred()
            ? "Editing queue    Esc sends original" : "Editing queue    Esc back"));
    } else if (setting) {
        frame.push_back(std::string(rose) + "  " + safe("/approve [on|off]    Enter apply    Esc back"));
    } else if (approval) {
        const auto hint = choice == ShellChoice::Deny
            ? (width >= 41 ? "Optional reason    Enter deny    Esc back" :
               width >= 29 ? "Optional reason    Enter deny" : "Enter to deny")
            : choice == ShellChoice::Approve ? "Approve once?" : width >= 23 ? "Run this shell command?" : "Run command?";
        frame.push_back(std::string(rose) + "  " + safe(hint));
    } else if (menu) frame.push_back(std::string(muted) + safe(suggestions.picking_skill()
        ? "  Up/Down select    Enter toggle    Esc cancel"
        : suggestions.picking()
        ? "  Up/Down select    Enter switch    Esc cancel"
        : "  Up/Down select    Right complete    Enter run    Esc dismiss"));
    else if (guidance) frame.push_back(std::string(rose) + "  " +
        safe(width < 48 ? "Enter retry  Esc back" : "Summary guidance    Enter regenerate    Esc back"));
    else if (!browser && !app.staged().empty() && !review) {
        std::string tags;
        std::int64_t cost = 0;
        for (const auto& skill : app.staged()) {
            tags += "[" + skill.name + "] ";
            cost += message_tokens(skill.text);
        }
        frame.push_back(std::string(rose) + "  " + safe(tags + " ~" + std::to_string(cost) +
            " tokens   F2 preview   Backspace at start removes"));
    }
    else if (top_ >= 0) frame.push_back(std::string(lavender) + "  " +
        safe(std::to_string(last_page_ - top) +
             (last_page_ - top == 1 ? " line" : " lines") + " below    End to follow"));
    else frame.push_back(rule);
    int cursor_row = 0, cursor_column = 0;
    draft_.clear();
    const bool choosing = approval && choice != ShellChoice::Deny && !setting;
    if (choosing) {
        const bool confirm = choice == ShellChoice::Approve;
        frame.push_back(std::string(rose) + "  " + (confirm ? "Enter approve" : "Y approve"));
        frame.push_back(std::string(rose) + "  " +
                        (confirm ? "Esc back" : width >= 27 ? "N deny with optional reason" : "N deny"));
        frame.push_back(std::string(muted) + "  " + (confirm ? "" : safe("Esc cancel turn    /approve for later calls")));
        footer(frame, app, size.width, rule, {});
    } else if (review && !guidance && !setting) {
        auto hint = [&](const char* line) { frame.push_back(std::string(rose) + "  " + safe(line)); };
        if (!app.busy() && width < 43) {
            hint(app.summary_ready() ? "A accept" : "Needs retry");
            hint("R retry S steer");
            hint("Esc close");
        } else {
            hint(app.busy() ? "Esc cancel" : app.summary_ready()
                ? "A accept    R retry    S steer    Esc close" : "R retry    S steer    Esc close");
            frame.push_back(std::string(muted) + "  " + safe("Up/Down or wheel to scroll    PgUp/PgDn    End follows"));
            frame.emplace_back();
        }
        if (app.busy()) spinner_ = spinner_frame();
        footer(frame, app, size.width, rule, spinner_);
    } else if (browser) {
        auto hint = [&](const std::string& text, const char* style = muted) {
            frame.push_back(std::string(style) + "  " + safe(text));
        };
        if (listing) {
            hint("Up/Down select   Enter view   R resume   Esc close", rose);
            hint("Sent/received tokens and active session time");
        } else {
            hint("Request " + std::to_string(browser->request) + "/" +
                 std::to_string(browser->view->position.request) + "   Left/Right select   F2 inspect", rose);
            hint(inspecting ? "Scroll to read   Esc back" : "Scroll to read   R resume   Esc back");
        }
        if (browser->error.empty() && browser->view && browser->request)
            hint(browser->view->details.at(browser->request-1));
        else hint(browser->error, red);
        frame.push_back(rule);
        hint(listing ? "Project history" : browser->view->position.path.filename().string(), lavender);
    } else {
        if (question_height) {
            for (int i = 0; i < question_height; ++i) {
                const auto text = i == question_height - 1 && question_height < int(question_rows.size())
                    ? safe("... see full question in the tool action above") : question_rows[i].text;
                frame.push_back(std::string(rose) + (i == 0 ? "  ? " : "    ") + text);
            }
        }
        draft_top_ = static_cast<int>(frame.size());
        if (edit) {
            // The original prompt stays below the rule. Only the queued entry
            // owns the cursor and selection until the edit is finished.
            auto saved = wrap(edit->saved_prompt.draft, width, Text::npos, draft_height_);
            for (int i = 0; i < draft_height_; ++i) {
                if (i >= static_cast<int>(saved.rows.size())) frame.emplace_back();
                else frame.push_back(std::string(muted) + (i ? "    " : "  > ") + saved.rows[i].text);
            }
            draft_top_ = queue_top + panel.edit_row;
            draft_height_ = panel.edit_height;
        } else frame.resize(frame.size() + draft_height_);
        const int last = std::max(0, static_cast<int>(draft_layout.rows.size()) - draft_height_);
        draft_first_ = std::clamp(draft_first_, std::max(0, draft_layout.cursor.row - draft_height_ + 1),
                                  std::min(last, draft_layout.cursor.row));
        draft_ = std::move(draft_layout.rows);
        for (int i = draft_first_; i < draft_first_ + draft_height_; ++i) {
            if (i >= static_cast<int>(draft_.size())) break;
            draft_[i].style = ink;
            auto prompt = std::string(edit ? queued : rose) + (i == 0 ? "  > " : "    ") + ink;
            frame[draft_top_ + i - draft_first_] = prompt + (selecting_draft_ || editor.selected()
                ? selection_.render(draft_[i], i, editor.selected()) : draft_[i].text);
        }
        if (app.busy() && !approval) spinner_ = spinner_frame();
        footer(frame, app, size.width, rule, spinner_);
        cursor_row = draft_top_ + draft_layout.cursor.row - draft_first_;
        cursor_column = 4 + draft_layout.cursor.column;
    }

    std::optional<Cell> cursor;
    if (!browser && !inspecting && (!review || guidance || setting) && !choosing) cursor = Cell{cursor_row, cursor_column};
    screen_.present(std::move(frame), size, {visible, last_page_, top}, cursor);
}
}
