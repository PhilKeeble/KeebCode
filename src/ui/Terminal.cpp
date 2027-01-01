#include "ui/Terminal.hpp"
#include "app/Commands.hpp"
#include "ui/View.hpp"
#include "remote/Remote.hpp"
#include <cstdlib>
#include "ui/WindowsInput.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <clocale>
#include <exception>
#include <optional>
#include <utility>

namespace keeb {
namespace {
class Terminal {
public:
    Terminal(std::filesystem::path directory, Settings settings)
        : app_(std::move(directory), std::move(settings)) {}

    void run() {
        if (std::getenv("KEEBCODE_REMOTE")) remote_.toggle(app_);
        Size previous{};
        bool dirty = true;
        while (!quit_ && !console_.closed()) {
            auto size = console_.size();
            bool updates = app_.drain();
            const auto waiting = app_.queue().size();
            auto change = remote_.pump(app_, suggestions_, pasting_ || editing_queue() || !editor_.draft.empty() ||
                                       choice_ != ShellChoice::Review);
            if (change.quit) break;
            if (change.clear) view_.clear_history();
            if (change.draw && app_.queue().size() <= waiting) view_.follow();
            if (updates || change.draw || dirty || previous != size) {
                if (!pasting_) sync_draft();
                view_.draw(app_, editor_, suggestions_, size, remote_.enabled(), guidance_, choice_,
                           editing_queue() ? &*queue_edit_ : nullptr);
                app_.run_queued();
            } else if (app_.busy()) view_.animate(size);
            previous = size;
            const bool partial = !pending_.empty() || windows_.pending();
            // Collect streamed fragments for roughly one display frame at a
            // time. Input wakes the poll immediately even during generation.
            const bool streaming = app_.busy() && !app_.approval_row();
            auto bytes = console_.read(partial ? 45 : streaming ? 16 : remote_.enabled() ? 20 : 250);
            if (console_.windows_input()) windows_.append(bytes, pending_);
            else pending_ += bytes;
            dirty = !pending_.empty();
            std::string_view remaining(pending_);
            while (!remaining.empty() && !quit_) {
                auto key = next_key(remaining, bytes.empty());
                if (key.empty()) break;
                handle(key, std::max(1, size.height - 10));
                remaining.remove_prefix(key.size());
            }
            pending_.erase(0, pending_.size() - remaining.size());
        }
        app_.stop_for_exit();
    }

private:
    Console console_;
    WindowsInput windows_;
    Controller app_;
    Remote remote_;
    Editor editor_;
    std::optional<QueueEdit> queue_edit_;
    std::optional<Editor> held_;
    std::optional<Editor> held_chat_;
    std::optional<std::size_t> approval_row_;
    ShellChoice choice_ = ShellChoice::Review;
    bool guidance_ = false;
    View view_;
    Suggestions suggestions_;
    bool pasting_ = false, quit_ = false, overflow_ = false;
    std::string paste_;
    std::string pending_;

    bool editing_queue() const { return queue_edit_ && !held_ && !held_chat_; }

    void finish_edit(bool save) {
        try {
            app_.finish_queue_edit(save ? &editor_.draft : nullptr);
        } catch (const std::exception& e) {
            queue_edit_->error = e.what();
            return;
        }
        editor_ = std::move(queue_edit_->saved_prompt);
        queue_edit_.reset();
        view_.clear_selection();
        sync_draft();
    }

    void vertical(int direction) {
        if (app_.inspecting()) return view_.scroll(direction);
        if (suggestions_.open()) return suggestions_.move(direction);
        if (editor_.vertical(direction, view_.draft_width()) || held_ || held_chat_ ||
            app_.queue().empty() || view_.draft_width() <= 0) return;

        const auto messages = app_.queue();
        auto index = app_.queue_edit().value_or(messages.size());
        // Never lose a changed entry or commit it just by moving the cursor.
        if (queue_edit_ && editor_.draft != messages[index]) return;
        if (direction < 0) {
            if (!index) return;
            --index;
        } else {
            if (!queue_edit_) return;
            if (++index == messages.size()) return finish_edit(false);
        }
        if (!queue_edit_) queue_edit_ = QueueEdit{std::move(editor_), {}};
        app_.edit_queued(index);
        editor_ = {};
        editor_.insert(messages[index]);
        view_.clear_selection();
    }

    // Questions, denial reasons and summary retries must not consume a chat draft.
    void sync_draft() {
        const auto approval = app_.approval_row();
        const bool prompting = approval || app_.waiting_question();
        if (prompting && !held_chat_) {
            held_chat_ = std::exchange(editor_, {});
            suggestions_.close();
        } else if (!prompting && held_chat_) {
            editor_ = std::move(*held_chat_);
            held_chat_.reset();
            if (!queue_edit_) suggestions_.refresh(editor_.draft);
        }
        if (approval != approval_row_) {
            approval_row_ = approval;
            choice_ = ShellChoice::Review;
            if (approval) editor_ = {};
        }
        if (app_.reviewing() && !held_) {
            held_ = std::exchange(editor_, {});
            suggestions_.close();
        } else if (!app_.reviewing() && held_) {
            editor_ = std::move(*held_);
            held_.reset();
            guidance_ = false;
            choice_ = ShellChoice::Review;
            if (!queue_edit_) suggestions_.refresh(editor_.draft);
        }
    }

    bool approval_key(std::string_view key, int page) {
        const bool escape = key == "\033" || key == "\033[27u";
        if (escape) {
            if (choice_ == ShellChoice::Review) app_.cancel();
            else {
                choice_ = ShellChoice::Review;
                editor_ = {};
                view_.show_command();
            }
        } else if (key == "\004" && editor_.draft.empty()) quit_ = true;
        else if (!view_.can_review()) return true;
        else if (key == "\033[5~") view_.scroll(-page);
        else if (key == "\033[6~") view_.scroll(page);
        else if (key == "\r" || key == "\033[13u") {
            if (choice_ != ShellChoice::Review) {
                if (remote_.enabled()) remote_.invalidate();
                if (!app_.decide_shell(choice_ == ShellChoice::Approve, editor_.draft))
                    view_.follow();
            }
        } else if (choice_ == ShellChoice::Deny) {
            // Normal editing, including multiline paste, but no slash commands or shortcuts.
            return key == "\t" || key == "\033[9u" || key == "\033[Z" || key == "\033[9;2u" ||
                   key == "\033[27;2;9~" || key == "\033OQ" || key == "\033[12~";
        } else if (key == "\033[A" || key == "\033OA") view_.scroll(-1);
        else if (key == "\033[B" || key == "\033OB") view_.scroll(1);
        else if (key == "\033[H" || key == "\033[1~") view_.show_command();
        else if (key == "\033[F" || key == "\033[4~") view_.follow();
        else if (key == "y" || key == "Y") choice_ = ShellChoice::Approve;
        else if (key == "n" || key == "N") choice_ = ShellChoice::Deny;
        else choice_ = ShellChoice::Review;
        return true;
    }

    bool review_key(std::string_view key, int page) {
        const bool escape = key == "\033" || key == "\033[27u";
        if (guidance_) {
            if (escape || key == "\r" || key == "\033[13u") {
                if (escape || app_.retry_summary(editor_.draft)) {
                    guidance_ = false;
                    editor_ = {};
                }
                return true;
            }
            return key == "\t" || key == "\033[Z" || key == "\033[9;2u" ||
                   key == "\033OQ" || key == "\033[12~";
        }
        if (escape) app_.discard_summary();
        else if (key == "\033[A" || key == "\033OA") view_.scroll(-1);
        else if (key == "\033[B" || key == "\033OB") view_.scroll(1);
        else if (key == "\033[5~") view_.scroll(-page);
        else if (key == "\033[6~") view_.scroll(page);
        else if (key == "\033[F" || key == "\033[4~") view_.follow();
        else if (!app_.busy()) {
            if (key == "a" || key == "A") app_.accept_summary();
            else if (key == "r" || key == "R") app_.retry_summary();
            else if (key == "s" || key == "S") guidance_ = true;
        }
        return true;
    }

    void handle(std::string_view key, int page) {
        // A denial can expose another call immediately. Buffered keystrokes
        // belong to the previous prompt until the new one has been painted.
        if (approval_row_ != app_.approval_row() && !pasting_) return;
        if (!pasting_) {
            if (auto event = mouse_event(key)) return mouse(*event);
            if (key == "\003" || key == "\033[99;5u") return copy_selection();
            if (key == "\033" || key == "\033[27u") {
                if (editor_.selected()) return editor_.deselect();
                if (view_.clear_selection()) return;
            }
        }
        // The review screens hold the chat draft separately. Give an explicit
        // slash command its own input, never reinterpreting a denial or guidance.
        if (!pasting_ && key == "/" && choice_ == ShellChoice::Review && !guidance_ &&
            (app_.approval_row() || app_.reviewing())) {
            choice_ = ShellChoice::Setting;
            return insert(key);
        }
        if (choice_ == ShellChoice::Setting && !pasting_) {
            if (key == "\r" || key == "\033[13u") {
                if (!approval_command(editor_.draft)) return app_.input_error("Use /approve, /approve on or /approve off.");
                if (remote_.enabled()) remote_.invalidate();
                app_.send(editor_.draft);
            } else if (key != "\033" && key != "\033[27u") {
                if (key == "\004" || key == "\033OQ" || key == "\033[12~") return;
                return dispatch(key, page);
            }
            choice_ = ShellChoice::Review;
            editor_ = {};
            return;
        }
        if (app_.approval_row() && !pasting_ && key != "\033[200~" && approval_key(key, page))
            return;
        if (app_.reviewing() && !pasting_ && key != "\033[200~" && review_key(key, page)) {
            sync_draft();
            return;
        }
        const auto length = editor_.draft.size();
        const bool selected = editor_.selected();
        if (!pasting_ && remote_.enabled() && (key == "\r" || key == "\033[13u" ||
                key == "\033OQ" || key == "\033[12~" || app_.browser() || suggestions_.picking()))
            remote_.invalidate((!editing_queue() && editor_.draft == "/new") || bool(app_.browser()));
        dispatch(key, page);
        if (!pasting_ && (editor_.draft.size() != length || key == "\033[201~" ||
                          (selected && !editor_.selected()))) {
            view_.clear_selection();
            if (editing_queue()) queue_edit_->error.clear();
            else if (!app_.reviewing() && !held_chat_ && !suggestions_.picking())
                suggestions_.refresh(editor_.draft);
        }
    }

    void copy_selection() {
        if (!editor_.selected()) return console_.copy(view_.take_selection());
        console_.copy(editor_.draft);
        editor_.deselect();
    }

    void mouse(Mouse event) {
        if (event.action == Mouse::Right) return copy_selection();
        if (event.action == Mouse::Press) editor_.deselect();
        if (event.action != Mouse::WheelUp && event.action != Mouse::WheelDown)
            return view_.select(event);
        const int lines = event.action == Mouse::WheelUp ? -3 : 3;
        if (app_.browser() && !app_.browser()->view) {
            view_.clear_selection();
            return app_.browse(Controller::Browse::Move, lines);
        }
        view_.scroll(lines);
        view_.select({Mouse::Drag, event.column, event.row});
    }

    void complete() {
        editor_.draft = suggestions_.current();
        editor_.move_to(editor_.draft.size());
    }

    void browse(std::string_view key, int page) {
        bool list = !app_.browser()->view;
        int lines = 0;
        if (key == "\033[A" || key == "\033OA") lines = -1;
        if (key == "\033[B" || key == "\033OB") lines = 1;
        if (key == "\033[5~") lines = -page;
        if (key == "\033[6~") lines = page;
        if (lines && !list) return view_.scroll(lines);
        if (key == "\033[F" || key == "\033[4~") return view_.follow();
        if (lines) app_.browse(Controller::Browse::Move, lines);
        else if (key == "\033" || key == "\033[27u") app_.browse(Controller::Browse::Back);
        else if (key == "\r" || key == "\033[13u") app_.browse(Controller::Browse::Open);
        else if (key == "r" || key == "R") app_.browse(Controller::Browse::Resume);
        else if (key == "\033OQ" || key == "\033[12~") app_.browse(Controller::Browse::Inspect);
        else if (key == "\033[D" || key == "\033[C") app_.browse(Controller::Browse::Move, key == "\033[D" ? -1 : 1);
        else return;
        view_.clear_history();
        view_.follow();
    }

    void dispatch(std::string_view key, int page) {
        if (key == "\033[200~") {
            if (choice_ == ShellChoice::Approve) choice_ = ShellChoice::Review;
            pasting_ = true;
            return;
        }
        if (pasting_ && choice_ != ShellChoice::Setting &&
            (suggestions_.picking() || (app_.reviewing() && !guidance_) ||
             (approval_row_ && choice_ != ShellChoice::Deny))) {
            if (key == "\033[201~") pasting_ = false;
            return;
        }
        if (app_.browser()) {
            if (key == "\033[201~") pasting_ = false;
            else if (!pasting_) browse(key, page);
            return;
        }
        if (key == "\033[201~") {
            pasting_ = false;
            if (!overflow_) editor_.insert(paste_);
            paste_.clear();
            overflow_ = false;
            return;
        }
        if (pasting_) {
            if (key == "\r" || key == "\n") insert("\n");
            else if (key == "\t" || static_cast<unsigned char>(key.front()) >= 32) insert(key);
            return;
        }
        bool up = key == "\033[A" || key == "\033OA";
        bool down = key == "\033[B" || key == "\033OB";
        if (up || down) return vertical(up ? -1 : 1);
        if (suggestions_.picking()) {
            if (key == "\r" || key == "\033[13u") {
                try {
                    if (suggestions_.picking_skill()) app_.toggle_skill(suggestions_.current());
                    else app_.select_model(suggestions_.current());
                } catch (const std::exception& e) { app_.input_error(e.what()); }
                view_.follow();
            } else if (key != "\033" && key != "\033[27u") return;
            return suggestions_.close();
        }
        if (key == "\033[5~") return view_.scroll(-page);
        if (key == "\033[6~") return view_.scroll(page);
        if (key == "\033[F" || key == "\033[4~") {
            editor_.move_to(editor_.draft.size());
            return view_.follow();
        }
        if (key == "\033OQ" || key == "\033[12~") {
            editor_.deselect();
            view_.clear_selection();
            app_.inspect();
            return view_.follow();
        }
        if (key == "\033" || key == "\033[27u") {
            if (app_.inspecting()) { app_.inspect(); view_.follow(); }
            else if (suggestions_.open()) suggestions_.close();
            else if (editing_queue()) finish_edit(false);
            else if (app_.busy() || app_.waiting_question()) app_.cancel();
            return;
        }
        if (app_.inspecting()) return;
        if (key == "\001" || key == "\033[97;5u" || key == "\033[27;5;97~") {
            view_.clear_selection();
            suggestions_.close();
            return editor_.select_all();
        }
        if (key == "\004" && editor_.draft.empty()) { quit_ = true; return; }
        if (key == "\t" || key == "\033[9u") return app_.cycle();
        if (key == "\033[Z" || key == "\033[9;2u" || key == "\033[27;2;9~") return app_.cycle_mode();
        if (key == "\033[D") return editor_.left();
        if (key == "\033[C") {
            if (suggestions_.open() && editor_.cursor == editor_.draft.size()) return complete();
            return editor_.right();
        }
        if (key == "\033[H") { editor_.move_to(0); return; }
        if (key == "\177" || key == "\b") {
            if (!editor_.cursor && !held_ && !held_chat_ && !queue_edit_) return app_.drop_skill();
            return editor_.backspace();
        }
        if (key == "\033[3~") return editor_.erase();
        if (key == "\033[13;2u" || key == "\033[27;2;13~" || key == "\033\r" || key == "\n")
            return insert("\n");
        if (key == "\r" || key == "\033[13u") {
            if (editing_queue()) return finish_edit(true);
            if (app_.waiting_question()) {
                if (app_.send(editor_.draft)) {
                    editor_ = {};
                    sync_draft();
                }
                return view_.follow();
            }
            if (suggestions_.open() && editor_.draft != suggestions_.current()) {
                complete();
                if (editor_.draft == "/new" || quits(editor_.draft)) return;
            }
            if (editor_.draft == "/remote") {
                editor_ = {};
                suggestions_.close();
                remote_.toggle(app_);
                return view_.follow();
            }
            if (quits(editor_.draft)) { quit_ = true; return; }
            if (editor_.draft == "/skill") {
                if (!app_.can_switch_model())
                    return app_.input_error("Finish the current operation before selecting skills.");
                editor_ = {};
                suggestions_.close();
                try {
                    auto names = app_.skill_names();
                    if (names.empty()) return app_.input_error("No unused skills. Add .md files in ~/.keebcode/skills/.");
                    suggestions_.show_skills(names, app_.staged());
                } catch (const std::exception& e) { app_.input_error(e.what()); }
                return;
            }
            if (editor_.draft == "/models") {
                if (!app_.can_switch_model())
                    return app_.input_error("Finish the current operation before switching models.");
                editor_ = {};
                return suggestions_.show_models(app_.settings());
            }
            const auto waiting = app_.queue().size();
            if (app_.send(editor_.draft)) {
                if (editor_.draft == "/new" || app_.browser()) view_.clear_history();
                editor_ = {};
                sync_draft();
                if (app_.queue().size() > waiting) return;
            }
            return view_.follow();
        }
        if (static_cast<unsigned char>(key.front()) >= 32) insert(key);
    }

    void insert(std::string_view text) {
        if (overflow_) return;
        if (text.size() + paste_.size() + editor_.retained_size() > 1024 * 1024) {
            overflow_ = pasting_;
            app_.input_error("Input exceeded 1 MiB. Draft unchanged.");
            return;
        }
        try { validate_utf8(text); }
        catch (const std::exception&) { return; }
        if (pasting_) paste_ += text;
        else editor_.insert(text);
    }
};
}

void run_terminal(const std::filesystem::path& directory, Settings settings) {
    std::setlocale(LC_CTYPE, "");
    Terminal(directory, std::move(settings)).run();
}
}
