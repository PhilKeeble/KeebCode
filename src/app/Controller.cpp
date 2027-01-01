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
std::string bracketed(const std::vector<std::string>& names) {
    if (names.empty()) return "none";
    std::string result;
    for (const auto& name : names) {
        if (!result.empty()) result += ", ";
        result += "[" + name + "]";
    }
    return result;
}

std::string read_instructions(const std::filesystem::path& path, const char* source) {
    try {
        const auto file = version(path);
        if (!file) return {};
        if (file->size > std::string{}.max_size()) throw std::length_error("File exceeds addressable memory.");
        auto text = read_bytes(path, *file, 0, static_cast<std::size_t>(file->size));
        validate_utf8(text);
        return text;
    } catch (const std::exception& e) {
        throw std::runtime_error(std::string("Cannot load ") + source + ". " + e.what());
    }
}

Session new_session(const std::filesystem::path& directory) {
    return {read_instructions(directory / "config" / "SYSTEM.md", "config/SYSTEM.md"),
            read_instructions("AGENTS.md", "workspace AGENTS.md")};
}
}

Controller::Controller(std::filesystem::path directory, Settings settings)
    : directory_(std::move(directory)), settings_(std::move(settings)), journal_(directory_),
      session_(new_session(directory_)) {
    catalog_ = load_catalog(settings_.tools);
    // First-load visibility only: local transcript, never model context.
    notice("Tools Loaded - " + bracketed(settings_.tools.enabled));
    std::vector<std::string> skill_names;
    for (const auto& entry : catalog_.entries) skill_names.push_back(entry.name);
    notice("Skills Loaded - " + bracketed(skill_names));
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
            if (u.search) {
                execution_->search = *u.search;
            } else if (!u.final) {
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
        auto next = new_session(directory_);
        auto catalog = load_catalog(settings_.tools);
        journal_.close(tokens_.current());
        approvals_enabled_ = true;
        web_enabled_ = true;
        web_.links.clear();
        zword_.reset();
        turn_mcp_definitions_.clear();
        initial_notices_.clear();
        schemas_counted_ = false;
        session_ = std::move(next);
        catalog_ = std::move(catalog);
        staged_.clear();
        tokens_ = {};
        tokens_.recount(session_.history());
        summary_attempted_ = false;
        resume_after_compaction_ = false;
        queued_messages_ = {};
        loop_detector_.reset();
        loop_detected_ = loop_interruption_ = tool_loop_persistent_ = loop_recovery_used_ = false;
        request_.clear();
    } else if (line == "/reload") {
        auto updated = load_settings(directory_ / "config");
        if (updated.history.enabled != settings_.history.enabled &&
            (session_.has_activity() || journal_.active()))
            throw std::runtime_error("Use /new before changing history.enabled.");
        auto catalog = load_catalog(updated.tools);
        const bool reset = updated.current().model != settings_.current().model ||
            updated.current().endpoint != settings_.current().endpoint ||
            updated.tools.enabled != settings_.tools.enabled || catalog.text != catalog_.text;
        if (reset) reset_measurements();
        settings_ = std::move(updated);
        catalog_ = std::move(catalog);
        journal_.set_interval(settings_.history.flush_interval_ms);
        summary_attempted_ = false;
        record_state(reset);
        notice("Reloaded configuration. Conversation retained.");
        check_budget();
    } else if (line == "/context") {
        const auto history = session_.history();
        const auto paused = history.interrupted();
        const auto inputs = input_usage(history);
        std::string instructions;
        for (const auto& file : history.instructions)
            instructions += file.name + " ~" + std::to_string(message_tokens(file.text)) + " tokens. ";
        notice(std::to_string(history.turns.size() - history.summarized - paused) + " complete turns. " +
                        (paused ? "Interrupted turns retained " + std::to_string(paused) + ". " : "") +
                        "\n" + std::to_string(inputs.users) + " protected user messages (~" +
                        std::to_string(inputs.user_tokens) + " tokens). " +
                        std::to_string(inputs.questions) + " answered questions (~" +
                        std::to_string(inputs.question_tokens) + " tokens).\n" +
                        std::to_string(history.skills.size()) + " active skills. " +
                        (catalog_.text.empty() ? "" : std::to_string(catalog_.entries.size()) +
                            " skills available (~" + std::to_string(message_tokens(catalog_.text)) +
                            " tokens). ") +
                        instructions +
                        (history.summarized ? "Summary active. " : "") +
                        token_status(tokens_.current(), settings_.current().context, 120));
    } else if (line == "/compact") {
        compact(false);
    } else if (line == "/web") {
        if (!has_web_tools(settings_.tools)) {
            notice("No web tools configured. Add web_search or web_fetch to tools.enabled and run /reload.");
            return;
        }
        web_enabled_ = !web_enabled_;
        reset_measurements();
        record_state(true);
        if (!web_enabled_) {
            notice("Web tools disabled. Previous results remain in the conversation.");
            return;
        }
        std::string message = "Web tools enabled.";
        for (const auto& name : settings_.tools.enabled) {
            if (name == "web_search") message += " Searches go to DuckDuckGo, then to Bing if blocked.";
            if (name == "web_fetch") message += " Fetch opens links from results.";
        }
        notice(std::move(message));
    } else if (line == "/zword") {
        toggle_zword();
    } else if (line == "/help") {
        notice(command_help());
    } else notice("Unknown command. Use /help.", Kind::Error);
}

bool Controller::send(const std::string& line) {
    // A setting change never decides a command already under review.
    if (approval_command(line)) {
        approvals_enabled_ = line == "/approve" ? !approvals_enabled_ : line == "/approve on";
        notice(approvals_enabled_ ? "Shell approval on. Review each model shell command."
                                  : approval_row() ? "Shell approval off for subsequent calls. Decide this command separately."
                                                   : "Shell approval off. Model shell commands run immediately.");
        return true;
    }
    if (review_ || approval_row()) return false;
    if (line == "/web" && (busy_ || question_)) {
        notice("Finish or cancel the current turn before toggling web tools.", Kind::Error);
        return false;
    }
    if (question_) return answer_question(line);
    if (queue_edit_) return false;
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
            queue_message(line);
            return true;
        }
        if (line.starts_with('/')) command(line);
        else if (line[first] == '!') local_command(line.substr(first + 1));
        else {
            if (!queued_messages_.empty()) {
                queue_message(line);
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
