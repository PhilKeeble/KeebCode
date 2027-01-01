#include "app/Controller.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>

namespace keeb {
using Clock = std::chrono::steady_clock;

void Controller::continue_turn(std::int64_t prompt) {
    const auto& p = settings_.current();
    if (prompt + p.max_tokens > p.context) {
        if (checkpoint_for_compaction("Reserving room to continue tool work.")) return;
        return abort_turn("Insufficient room to continue. Compact before retrying.");
    }
    const auto& pending = session_.pending();
    try { launch(p, session_.history(), pending.user, prompt, &pending); }
    catch (const std::exception& e) { return abort_turn(e.what()); }
}

void Controller::finish_generation(Update u) {
    if (!review_) turn_meter_.measured(u.usage.prompt, tokens_.committed_context());
    if (!review_) {
        const auto level = loop_detector_.finish_reasoning();
        if (level != LoopLevel::None) mark_loop("reasoning repeated across requests");
        if (level == LoopLevel::Persistent && !u.calls.empty()) loop_interruption_ = true;
    }
    const bool cancelled = worker_.get_stop_token().stop_requested();
    const bool success = u.kind != Kind::Error && !cancelled && !loop_interruption_;
    if (!success && u.kind != Kind::Error) {
        u.text = "Cancelled";
        u.kind = Kind::Error;
    }
    if (!u.text.empty()) notice(std::move(u.text), u.kind);
    auto record = [&] {
        journal_.finish_request(tokens_.current(), u.usage, loop_interruption_ ? "loop_detected" : cancelled ? "cancelled" :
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
        deliver_queued();
    } else {
        const auto& profile = settings_.current();
        const auto prompt = std::max<std::int64_t>(tokens_.prompt_estimate(), u.usage.prompt);
        const bool exhausted = !cancelled &&
            (compaction_due(prompt, settings_.compaction, profile) ||
             (u.length_limit && u.usage.prompt >= 0 && u.usage.completion >= 0 &&
              std::int64_t{u.usage.prompt} + u.usage.completion >= profile.context));
        abort_turn(loop_interruption_ ? "Reasoning loop interrupted." : "Generation interrupted.");
        if (exhausted && auto_compact("Generation reached the context threshold."))
            resume_after_compaction_ = true;
    }
}

void Controller::select_turn_tools() {
    turn_tools_ = tools_for_mode(settings_.tools, mode_, bool(zword_), web_enabled_);
    turn_mcp_definitions_ = zword_ && mode_ == Mode::Execute ? zword_->definitions() : Json::Array{};
}

Json::Array Controller::turn_definitions() const {
    auto all = definitions(turn_tools_);
    all.insert(all.end(), turn_mcp_definitions_.begin(), turn_mcp_definitions_.end());
    return all;
}

std::int64_t Controller::tool_context_tokens() const {
    auto all = turn_definitions();
    const auto schema = all.empty() ? 0 : message_tokens(Json(std::move(all)).dump());
    return schema + (catalog_.text.empty() ? 0 : message_tokens(catalog_.text));
}

bool Controller::start(const std::string& line) {
    const auto& p = settings_.current();
    // One snapshot governs every request and every tool dispatch in this turn.
    select_turn_tools();
    auto draft = message_tokens(line) + 4;
    for (const auto& skill : staged_) draft += message_tokens(skill.text);
    const auto prompt = tokens_.current().context.tokens + draft +
                        (schemas_counted_ ? 0 : tool_context_tokens());
    if (prompt + p.max_tokens > p.context) {
        if (session_.history().turns.empty() && !session_.instructions().empty()) {
            std::string names;
            for (const auto& file : session_.instructions()) {
                if (!names.empty()) names += " and ";
                names += file.name;
            }
            throw std::runtime_error("Full " + names + ", input and reply allowance exceed the client window. "
                                     "Shorten the draft, switch profiles or revise instructions and use /new. No text sent.");
        }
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
    session_.begin(line, !queued_messages_.empty());
    return true;
}

void Controller::launch(Profile p, History history, const std::string& user,
                        std::int64_t prompt, const Turn* pending) {
    // The inspector and worker only read this buffer until the final event.
    // Keep a single serialized request even for million-token profiles.
    auto options = request_options(p, nullptr);
    if (!review_) {
        auto all = turn_definitions();
        if (!all.empty()) options["tools"] = std::move(all);
        turn_meter_.request(session_.pending());
    }
    // Summary requests omit the catalog, like tool definitions.
    const auto catalog = review_ ? std::string{} : catalog_.text;
    request_ = request_body(options, history, user, pending, true, catalog);
    if (!review_) loop_detector_.begin_generation();
    ++request_number_;
    if (!review_ && !pending) {
        begin_history();
        journal_.user(user, tokens_.current());
    }
    const char* purpose = review_ ? "summary" : pending ? "continuation" : "chat";
    journal_.request(options, p.endpoint, purpose, user,
                     review_ ? int(review_->plan.prefix) : 0,
                     review_ ? int(review_->plan.keep_rounds) : 0, tokens_.current(), catalog);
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
