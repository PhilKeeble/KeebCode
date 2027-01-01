#include "app/Controller.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
namespace {
const char* event_type(Kind kind) {
    if (kind == Kind::Mark) return "mark";
    if (kind == Kind::Error) return "error";
    if (kind == Kind::Failure) return "failure";
    return "info";
}
}

void Controller::begin_history() {
    if (journal_.active() || !settings_.history.enabled) return;
    auto state = session_state(settings_, mode_name(), schemas_counted_, bool(zword_), web_enabled_);
    for (const auto& file : session_.instructions())
        state[file.name == "SYSTEM.md" ? "system_md" : "agents_md"] = file.text;
    journal_.begin(settings_.history, std::move(state));
    // Keep pre-chat notices in display order without creating empty sessions or copying ! output.
    for (auto index : initial_notices_) {
        const auto& entry = session_.transcript().at(index);
        journal_.event(event_type(entry.kind), {{"text", entry.text}});
    }
    initial_notices_.clear();
}

void Controller::record_state(bool reset) {
    journal_.event("state", {{"summary_attempted", summary_attempted_},
        {"state", session_state(settings_, mode_name(), schemas_counted_, bool(zword_), web_enabled_)},
        {"reset", reset}, {"totals", usage_json(tokens_.current())}});
}

void Controller::notice(std::string text, Kind kind) {
    if (journal_.active()) journal_.event(event_type(kind), {{"text", text}});
    else if (settings_.history.enabled) initial_notices_.push_back(session_.transcript().size());
    session_.notice(std::move(text), kind);
}

void Controller::resume_history(Replay& saved) {
    if (saved.position.path == journal_.path() && journal_.active()) return;
    auto config = settings_;
    const auto& state = saved.state;
    config.selected = state.at("profile").string();
    if (!config.profiles.contains(config.selected) ||
        config.current().model != state.at("model").string() ||
        config.current().endpoint != state.at("endpoint").string())
        throw std::runtime_error("Restore the original model profile and endpoint before resuming.");
    auto& profile = config.profiles.at(config.selected);
    const auto& effort = state.at("thinking").string();
    if (effort != profile.thinking && !effort.empty() &&
        std::ranges::find(profile.levels, effort) == profile.levels.end())
        throw std::runtime_error("Saved thinking level unavailable for this profile.");
    profile.thinking = effort;
    const auto& mode = state.at("mode").string();
    if (mode != "Plan" && mode != "Execute") throw std::runtime_error("Invalid saved mode");

    // Acquire the destination lock before giving up the active conversation.
    std::string last;
    if (saved.position.request)
        last = replay(saved.position.path, saved.position.request).request;
    Journal next(directory_);
    const bool reconnect_zword = state.contains("zword_mcp") && state.at("zword_mcp").boolean();
    const bool web_enabled = state.contains("web") && state.at("web").boolean();
    auto current = session_state(config, mode.c_str(), saved.counted, reconnect_zword, web_enabled);
    auto catalog = load_catalog(config.tools);
    const bool reset = (saved.session.history().summarized && !state.contains("protect_user_inputs")) ||
                       current.at("enabled_tools") != state.at("enabled_tools") ||
                       saved.last_catalog != catalog.text;
    auto backup = next.resume(saved.position, config.history.flush_interval_ms, current);
    journal_.close(tokens_.current());
    journal_ = std::move(next);
    approvals_enabled_ = true;
    web_enabled_ = web_enabled;
    web_.links = std::move(saved.web_links);
    zword_.reset();
    turn_mcp_definitions_.clear();
    settings_ = std::move(config);
    initial_notices_.clear();
    session_ = std::move(saved.session);
    queued_messages_ = std::move(saved.queued);
    loop_detected_ = saved.loop_detected;
    loop_interruption_ = tool_loop_persistent_ = loop_recovery_used_ = false;
    loop_detector_.reset();
    question_ = std::move(saved.question);
    staged_.clear();
    tokens_ = saved.tokens;
    catalog_ = std::move(catalog);
    mode_ = mode == "Plan" ? Mode::Plan : Mode::Execute;
    if (question_) {
        const auto old_cost = saved.last_catalog.empty() ? 0 : message_tokens(saved.last_catalog);
        const auto new_cost = catalog_.text.empty() ? 0 : message_tokens(catalog_.text);
        tokens_.resume_tools(new_cost - old_cost);
        select_turn_tools();
        call_index_ = 0;
        auto call = session_.pending().rounds.back().calls.at(0);
        execution_ = Execution{std::move(call), static_cast<std::size_t>(turn_tools_.max_result_bytes)};
        execution_->queued = false;
    }
    schemas_counted_ = saved.counted;
    summary_attempted_ = saved.summary_attempted;
    resume_after_compaction_ = false;
    request_ = std::move(last);
    if (reset) {
        reset_measurements();
        record_state(true);
    }
    const auto paused = session_.history().interrupted();
    std::string message = "Session resumed. Shell approval on. ";
    if (!backup.empty()) message += "Fragment saved to " + backup.filename().string() + ". ";
    if (paused) message += std::to_string(paused) +
        (paused == 1 ? " interrupted turn restored. " : " interrupted turns restored. ");
    notice(message + "Further turns append to the original log.");
    // Restored user input can put a saved session over the threshold.
    // Resume is local. Wait for an explicit request before generating anything.
    check_budget(false);
    if (reconnect_zword) toggle_zword();
}

void Controller::browse(Browse action, int step) {
    auto& b = *browser_;
    b.error.clear();
    try {
        if (action == Browse::Back) {
            if (!b.body.empty()) b.body.clear();
            else if (b.view) b.view.reset();
            else browser_.reset();
            return;
        }
        if (!b.view) {
            if (b.items.empty()) return;
            b.selected = std::clamp(b.selected + step, 0, int(b.items.size()) - 1);
            if (action == Browse::Open || action == Browse::Resume) {
                b.view = replay(b.items.at(b.selected).path);
                b.request = b.view->position.request;
            }
        }
        if (!b.view) return;
        if (action == Browse::Resume && b.body.empty()) {
            resume_history(*b.view);
            browser_.reset();
            return;
        }
        if (b.view->position.request == 0) return;
        b.request = std::clamp(b.request + step, 1, b.view->position.request);
        if (action == Browse::Inspect && !b.body.empty()) b.body.clear();
        else if (action == Browse::Inspect || (!b.body.empty() && step))
            b.body = replay(b.view->position.path, b.request).request;
    } catch (const std::exception& e) {
        b.error = std::string("History. ") + e.what();
    }
}
}
