#include "app/Controller.hpp"
#include "app/Commands.hpp"
#include "app/Status.hpp"
#include "data/Utf8.hpp"
#include "host/Files.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace keeb {
namespace {
Session workspace_session() {
    const std::filesystem::path path = "AGENTS.md";
    try {
        const auto file = version(path);
        if (!file) return {};
        if (file->size > std::string{}.max_size()) throw std::length_error("File exceeds addressable memory.");
        auto text = read_bytes(path, *file, 0, static_cast<std::size_t>(file->size));
        validate_utf8(text);
        return Session(std::move(text));
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("Cannot load workspace AGENTS.md. ") + e.what());
    }
}
}

Controller::Controller(std::filesystem::path directory, Settings settings)
    : directory_(std::move(directory)), settings_(std::move(settings)), journal_(directory_),
      session_(workspace_session()) {
    tokens_.recount(session_.history());
}

Controller::~Controller() {
    shutting_down_ = true;
    if (busy_) cancel();
    if (worker_.joinable()) {
        worker_.join();
    }
    if (busy_) drain();
    stop_jobs();
    journal_.close(tokens_.current());
}

void Controller::post(Update update) {
    std::lock_guard lock(mutex_);
    updates_.push_back(std::move(update));
}

bool Controller::drain() {
    std::vector<Update> batch;
    {
        std::lock_guard lock(mutex_);
        batch.swap(updates_);
    }
    for (auto& u : batch) {
        if (connecting_zword_) {
            if (!u.final) {
                notice(std::move(u.text));
            } else {
                connecting_zword_ = false;
                busy_ = false;
                if (u.connected_mcp) {
                    zword_ = std::move(u.connected_mcp);
                    reset_measurements();
                    record_state(true);
                    notice("Zword MCP active: " + std::to_string(zword_->size()) +
                           " tools available in Execute. Model shell disabled.");
                } else notice("Zword MCP failed: " + u.text, Kind::Error);
            }
            continue;
        }
        if (u.fragment) {
            const auto& part = *u.fragment;
            tokens_.tool_fragment(part.name.size() + part.arguments.size());
            if (part.index >= previews_.size()) previews_.resize(part.index + 1);
            previews_[part.index].append(part.name, part.arguments);
            continue;
        }
        if (execution_) {
            if (!u.final) {
                if (execution_->limit) {
                    if (u.kind == Kind::Output) journal_.stream(u.kind, u.text);
                    else journal_.event("diff", {{"text", u.text}});
                }
                if (u.kind == Kind::Output) session_.append(u.kind, u.text);
                else session_.notice(std::move(u.text), u.kind);
            } else finish_tool(std::move(u), worker_.get_stop_token().stop_requested());
            continue;
        }
        if (!u.final) {
            journal_.stream(u.kind, u.text);
            tokens_.append(u.kind, u.text);
            if (review_ && u.kind == Kind::Answer) review_->answer += u.text;
            if (!review_ || reviewing()) session_.append(u.kind, u.text);
            if (!review_ && u.kind == Kind::Thinking) {
                const auto level = loop_detector_.reasoning(u.text);
                if (level != LoopLevel::None) mark_loop("reasoning repeated");
                if (level == LoopLevel::Persistent && !loop_interruption_) {
                    loop_interruption_ = true;
                    worker_.request_stop();
                }
            }
            continue;
        }
        previews_.clear();
        finish_generation(std::move(u));
    }
    const bool refresh = update_jobs();
    journal_.flush();
    if (auto error = journal_.take_error(); !error.empty()) {
        session_.notice("History recording stopped. " + error, Kind::Error);
        return true;
    }
    return refresh || !batch.empty();
}

void Controller::cancel() {
    loop_interruption_ = false;
    if (question_) {
        question_.reset();
        execution_.reset();
        abort_turn("Cancelled.");
        return;
    }
    if (execution_ && execution_->queued) {
        finish_tool({Kind::Failure, "Cancelled", true}, true);
        return;
    }
    if (busy_) worker_.request_stop();
}

void Controller::stop_for_exit() {
    shutting_down_ = true;
    if (busy_) cancel();
}

void Controller::cycle() {
    if (busy_ || review_ || question_) return;
    auto& p = settings_.profiles.at(settings_.selected);
    if (p.levels.empty()) {
        notice("Thinking levels are not configured for this profile.");
        return;
    }
    auto it = std::ranges::find(p.levels, p.thinking);
    if (it == p.levels.end() || ++it == p.levels.end()) it = p.levels.begin();
    p.thinking = *it;
    record_state();
    notice("Thinking level changed to " + p.thinking);
}

void Controller::cycle_mode() {
    if (busy_ || review_ || question_) {
        notice("Finish or cancel the current operation before switching modes.");
        return;
    }
    mode_ = mode_ == Mode::Execute ? Mode::Plan : Mode::Execute;
    reset_measurements();
    record_state(true);
    notice(mode_ == Mode::Plan
        ? "Plan mode. Model tools are read-only. Your ! commands can still change files."
        : "Execute mode. All configured model tools are available.");
}

std::string Controller::status(int width) const {
    if (!settings_.show_usage) return {};
    return token_status(tokens_.current(), settings_.current().context, width);
}

void Controller::reset_measurements() {
    schemas_counted_ = false;
    session_.reset_measurements();
    tokens_.recount(session_.history());
}

void Controller::select_model(const std::string& id) {
    if (!can_switch_model() || !settings_.profiles.contains(id)) return;
    const bool reset = settings_.selected != id;
    if (reset) reset_measurements();
    settings_.selected = id;
    summary_attempted_ = false;
    record_state(reset);
    notice("Selected " + id + ". Conversation retained.");
    check_budget();
}

void Controller::command(const std::string& line) {
    if (line == "/history") {
        if (!settings_.history.enabled) {
            session_.notice("History disabled in settings.toml", Kind::Error);
            return;
        }
        journal_.flush(true);
        Browser browser;
        browser.items = list_history(journal_.directory(), journal_.prefix());
        browser_ = std::move(browser);
    } else if (line == "/new") {
        auto next = workspace_session();
        journal_.close(tokens_.current());
        approvals_enabled_ = true;
        zword_.reset();
        turn_mcp_definitions_.clear();
        initial_notices_.clear();
        schemas_counted_ = false;
        session_ = std::move(next);
        staged_.clear();
        tokens_ = {};
        tokens_.recount(session_.history());
        summary_attempted_ = false;
        resume_after_compaction_ = false;
        queued_messages_.clear();
        queued_bytes_ = 0;
        loop_detector_.reset();
        loop_detected_ = loop_interruption_ = tool_loop_persistent_ = loop_recovery_used_ = false;
        request_.clear();
    } else if (line == "/reload") {
        auto updated = load_settings(directory_ / "config");
        if (updated.history.enabled != settings_.history.enabled &&
            (session_.has_activity() || journal_.active()))
            throw std::runtime_error("Use /new before changing history.enabled.");
        bool reset = updated.current().model != settings_.current().model ||
            updated.current().endpoint != settings_.current().endpoint ||
            updated.tools.enabled != settings_.tools.enabled;
        if (reset) reset_measurements();
        settings_ = std::move(updated);
        journal_.set_interval(settings_.history.flush_interval_ms);
        summary_attempted_ = false;
        record_state(reset);
        notice("Reloaded configuration. Conversation retained.");
        check_budget();
    } else if (line == "/context") {
        const auto history = session_.history();
        const auto paused = history.interrupted();
        notice(std::to_string(history.turns.size() - history.summarized - paused) + " complete turns. " +
                        (paused ? "Interrupted turns retained " + std::to_string(paused) + ". " : "") +
                        std::to_string(history.pins.size()) + " pins. " +
                        std::to_string(history.skills.size()) + " active skills. " +
                        (history.instructions.empty() ? "" : "AGENTS.md ~" +
                            std::to_string(message_tokens(history.instructions)) + " tokens. ") +
                        (history.summarized ? "Summary active. " : "") +
                        token_status(tokens_.current(), settings_.current().context, 120));
    } else if (line == "/pin" || line.starts_with("/pin ")) {
        session_.pin(line.size() > 5 ? line.substr(5) : "");
        journal_.event("pin", {{"text", line.substr(5)}});
        summary_attempted_ = false;
        tokens_.recount(session_.history());
        check_budget();
    } else if (line == "/compact") {
        compact(false);
    } else if (line == "/approve" || line == "/approve on" || line == "/approve off") {
        approvals_enabled_ = line == "/approve" ? !approvals_enabled_ : line == "/approve on";
        notice(approvals_enabled_ ? "Shell approval on. Review each model shell command."
                                  : "Shell approval off. Model shell commands run immediately.");
    } else if (line == "/zword") {
        toggle_zword();
    } else if (line == "/help") {
        notice(command_help());
    } else notice("Unknown command. Use /help.", Kind::Error);
}

bool Controller::send(const std::string& line) {
    if (review_ || approval_row()) return false;
    if (question_) return answer_question(line);
    if (line == "/inspect") { inspect(); return true; }
    const auto first = line.find_first_not_of(" \t\n\r");
    if (line == "/mark" || line.starts_with("/mark ")) {
        if (line.find_first_not_of(" \t\r\n", 5) == line.npos) {
            notice("Use /mark followed by a note.", Kind::Error);
            return true;
        }
        begin_history();
        notice(line.substr(6), Kind::Mark);
        return true;
    }
    if (first == std::string::npos) return false;
    try {
        if (busy_) {
            if (line[first] == '/' || line[first] == '!' || (execution_ && !execution_->limit))
                return false;
            return queue_message(line);
        }
        if (line.starts_with('/')) command(line);
        else if (line[first] == '!') local_command(line.substr(first + 1));
        else {
            if (!queued_messages_.empty()) {
                if (!queue_message(line)) return false;
                deliver_queued();
                return true;
            }
            loop_recovery_used_ = false;
            return start(line);
        }
        return true;
    } catch (const std::exception& e) {
        notice(e.what(), Kind::Error);
        return false;
    }
}

}
