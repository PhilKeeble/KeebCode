#include "app/Controller.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace keeb {
using Clock = std::chrono::steady_clock;

bool Controller::steer(const std::string& line) {
    if (worker_.get_stop_token().stop_requested() && !steering()) return false;
    const auto& p = settings_.current();
    const auto cost = message_tokens(line);
    // Interrupted output is display-only. For tools, reserve room for the
    // current result and the minimum share of each remaining call.
    auto prompt = tokens_.prompt_estimate();
    if (execution_) {
        const auto remaining = session_.pending().rounds.back().calls.size() - call_index_ - 1;
        prompt = tokens_.current().context.tokens + (execution_->limit + 3) / 4 + 4 + 256 * remaining;
    }
    if (prompt + steering_tokens_ + cost + p.max_tokens >= p.context) {
        notice("Steering message exceeds available context. Draft unchanged.", Kind::Error);
        return false;
    }
    journal_.event("steer", {{"text", line}});
    session_.steer(line);
    steering_tokens_ += cost;
    if (!execution_) worker_.request_stop();
    return true;
}

void Controller::continue_turn(std::int64_t prompt) {
    const auto& p = settings_.current();
    prompt += steering_tokens_;
    if (prompt + p.max_tokens > p.context) {
        if (checkpoint_for_compaction("Reserving room to continue tool work.")) return;
        return abort_turn("Insufficient room to continue. Compact before retrying.");
    }
    if (steering()) session_.discard_partial_answer();
    const auto& pending = session_.pending();
    try { launch(p, session_.history(), pending.user, prompt, &pending); }
    catch (const std::exception& e) { return abort_turn(e.what()); }
    steering_tokens_ = 0;
}

void Controller::finish_generation(Update u) {
    if (!review_) turn_meter_.measured(u.usage.prompt, tokens_.committed_context());
    if (steering()) {
        // The old worker has finished. Never execute a call buffered in its final event.
        const auto prompt = u.usage.prompt >= 0 ? u.usage.prompt : tokens_.prompt_estimate();
        tokens_.finish(u.usage);
        journal_.finish_request(tokens_.current(), u.usage, "steered", u.first, u.answer, u.duration);
        return continue_turn(prompt);
    }
    const bool cancelled = worker_.get_stop_token().stop_requested();
    const bool success = u.kind != Kind::Error && !cancelled;
    if (!success && u.kind != Kind::Error) {
        u.text = "Cancelled";
        u.kind = Kind::Error;
    }
    if (!u.text.empty()) notice(std::move(u.text), u.kind);
    auto record = [&] {
        journal_.finish_request(tokens_.current(), u.usage, cancelled ? "cancelled" :
            u.length_limit ? "length" : !success ? "error" : u.calls.empty() ? "stop" : "tool_calls",
            u.first, u.answer, u.duration);
    };
    if (success && !u.calls.empty()) {
        if (review_) tokens_.finish(u.usage);
        else tokens_.finish_calls(u.usage, u.calls);
        record();
        busy_ = false;
        if (review_) {
            notice("Unexpected tool call in summary. Nothing executed.", Kind::Error);
            finish_summary(false);
        } else begin_tools(std::move(u.calls));
        return;
    }
    const auto prior = success && !review_ ? std::optional{session_.history()} : std::nullopt;
    const auto turn_size = tokens_.finish(u.usage, prior);
    record();
    busy_ = false;
    if (review_) {
        finish_summary(success);
        return;
    }
    if (success) {
        session_.finish(true, turn_size);
        journal_.end_turn(true, turn_size, tokens_.current());
        schemas_counted_ = true;
        summary_attempted_ = false;
        check_budget();
    } else {
        const auto& profile = settings_.current();
        const auto prompt = std::max<std::int64_t>(tokens_.prompt_estimate(), u.usage.prompt);
        const bool exhausted = !cancelled &&
            (compaction_due(prompt, settings_.compaction, profile) ||
             (u.length_limit && u.usage.prompt >= 0 && u.usage.completion >= 0 &&
              std::int64_t{u.usage.prompt} + u.usage.completion >= profile.context));
        abort_turn("Generation interrupted.");
        if (exhausted && auto_compact("Generation reached the context threshold."))
            resume_after_compaction_ = true;
    }
}

bool Controller::start(const std::string& line) {
    const auto& p = settings_.current();
    // One snapshot governs every request and every tool dispatch in this turn.
    turn_tools_ = tools_for_mode(settings_.tools, mode_, bool(zword_));
    turn_mcp_definitions_ = zword_ && mode_ == Mode::Execute ? zword_->definitions() : Json::Array{};
    auto tool_definitions = definitions(turn_tools_);
    tool_definitions.insert(tool_definitions.end(), turn_mcp_definitions_.begin(),
                            turn_mcp_definitions_.end());
    const auto schema = !schemas_counted_ && !tool_definitions.empty()
        ? message_tokens(Json(tool_definitions).dump()) : 0;
    auto draft = message_tokens(line) + 4 + schema;
    for (const auto& skill : staged_) draft += message_tokens(skill.text);
    const auto prompt = tokens_.current().context.tokens + draft;
    if (prompt + p.max_tokens > p.context) {
        if (session_.history().turns.empty() && !session_.instructions().empty())
            throw std::runtime_error("Full AGENTS.md, input and reply allowance exceed the client window. "
                                     "Shorten the draft, switch profiles or revise AGENTS.md and use /new. No text sent.");
        if (auto_compact("Reserving room for the next reply. Draft held locally.", draft))
            return false;
        throw std::runtime_error("Estimated input plus output exceeds the client window. "
                                 "Use /compact or adjust the profile. No text sent.");
    }
    if (!staged_.empty()) {
        begin_history();
        for (auto& skill : staged_) {
            journal_.event("skill", {{"name", skill.name}, {"text", skill.text}});
            session_.activate(std::move(skill));
        }
        staged_.clear();
        tokens_.recount(session_.history());
    }
    launch(p, session_.history(), line, prompt);
    session_.begin(line);
    return true;
}

void Controller::launch(Profile p, History history, const std::string& user,
                        std::int64_t prompt, const Turn* pending) {
    // The inspector and worker only read this buffer until the final event.
    // Keep a single serialized request even for million-token profiles.
    auto options = request_options(p, review_ ? nullptr : &turn_tools_);
    if (!review_ && !turn_mcp_definitions_.empty()) {
        auto all = definitions(turn_tools_);
        all.insert(all.end(), turn_mcp_definitions_.begin(), turn_mcp_definitions_.end());
        options["tools"] = std::move(all);
    }
    if (!review_) turn_meter_.request(session_.pending());
    request_ = request_body(options, history, user, pending);
    ++request_number_;
    if (!review_ && !pending) {
        begin_history();
        journal_.user(user, tokens_.current());
    }
    const char* purpose = review_ ? "summary" : steering() ? "steer" : pending ? "continuation" : "chat";
    journal_.request(options, p.endpoint, purpose, user,
                     review_ ? int(review_->plan.prefix) : 0,
                     review_ ? int(review_->plan.keep_rounds) : 0, tokens_.current());
    auto timed = settings_.show_timing;
    worker_ = std::jthread([this, p = std::move(p), timed](std::stop_token stop) {
        const auto started = Clock::now();
        Update final{Kind::Info, {}, true};
        try {
            final.calls = stream_chat(p, request_, stop, [&](Kind kind, const std::string& text) {
                if (final.first < 0) final.first = elapsed_ms(started);
                if (kind == Kind::Answer && final.answer < 0) final.answer = elapsed_ms(started);
                post({kind, text});
            }, final.usage, [&](ToolFragment fragment) {
                if (final.first < 0) final.first = elapsed_ms(started);
                Update progress{Kind::Info, {}};
                progress.fragment = std::move(fragment);
                post(std::move(progress));
            });
        } catch (const std::exception& e) {
            final.kind = Kind::Error;
            final.length_limit = dynamic_cast<const GenerationLimit*>(&e) != nullptr;
            final.text = e.what();
        }
        final.duration = elapsed_ms(started);
        if (stop.stop_requested()) {
            final.kind = Kind::Error;
            final.text = "Cancelled";
        } else if (timed && final.kind == Kind::Info) final.text = std::to_string(final.duration) + " ms";
        post(std::move(final));
    });
    tokens_.begin(prompt, review_.has_value());
    busy_ = true;
}
}
