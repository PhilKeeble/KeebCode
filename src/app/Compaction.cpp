#include "app/Controller.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace keeb {
void Controller::check_budget(bool allow_automatic) {
    if (question_) return;
    const auto context = tokens_.current().context.tokens;
    const auto& p = settings_.current();
    const bool due = compaction_due(context, settings_.compaction, p);
    if (due && allow_automatic && auto_compact("Context threshold reached.")) return;
    if (context + p.max_tokens > p.context)
        notice("Active history plus output exceeds the client window.", Kind::Error);
    else if (due)
        notice("Context threshold reached. Use /compact to review a summary.");
}

bool Controller::auto_compact(const std::string& reason, std::int64_t draft_tokens) {
    const auto& policy = settings_.compaction;
    if (!policy.enabled || !policy.automatic || summary_attempted_ || session_.history().turns.empty())
        return false;
    summary_attempted_ = true;
    try {
        compact(true, draft_tokens, {}, reason);
        return true;
    } catch (const std::exception& error) {
        notice(std::string("Automatic compaction skipped. ") + error.what(), Kind::Error);
        return false;
    }
}

bool Controller::checkpoint_for_compaction(const std::string& reason) {
    const auto& policy = settings_.compaction;
    if (!policy.enabled || !policy.automatic || summary_attempted_ ||
        !session_.pending_active()) return false;
    const auto retained = turn_meter_.interrupted_size(session_.pending());
    tokens_.abort_tools();
    session_.finish(false, retained);
    tokens_.recount(session_.history());
    journal_.end_turn(false, retained, tokens_.current());
    busy_ = false;
    try {
        const auto plan = plan_compaction(session_.history(), tokens_.current().context.tokens,
                                          policy, settings_.current(), tool_context_tokens());
        if (!plan.retains_tool_result) {
            notice("Tool work paused. Compaction cannot retain a completed tool result. "
                   "Use /compact or send a new instruction.", Kind::Error);
            return true;
        }
    } catch (const std::exception& error) {
        notice(std::string("Tool work paused. ") + error.what(), Kind::Error);
        return true;
    }
    if (auto_compact(reason)) resume_after_compaction_ = true;
    else notice("Tool work paused. Use /compact or send a new instruction.", Kind::Error);
    return true;
}

void Controller::recover_exhausted_turn(const std::string& reason) {
    abort_turn(reason);
    if (auto_compact("Context space exhausted during tool work."))
        resume_after_compaction_ = true;
}

void Controller::compact(bool automatic, std::int64_t draft_tokens, const std::string& steering,
                         const std::string& reason) {
    auto policy = settings_.compaction;
    if (!steering.empty()) policy.prompt += "\n\n" + steering;
    auto history = session_.history();
    auto profile = settings_.current();
    // Summary requests omit tools and the catalog. Reserve them exactly once
    // for the next ordinary request, even if the old prompt included them.
    select_turn_tools();
    const auto plan = plan_compaction(history, tokens_.current().context.tokens, policy, profile,
                                      draft_tokens + tool_context_tokens());
    const auto kept = history.turns.size() - plan.prefix;
    const bool interactive = !automatic || policy.preview_auto;
    // Each attempt starts from the same committed history. A retry never
    // includes the previous candidate or an unsent chat draft.
    if (review_) journal_.event("discard", {{"retry", true}});
    review_.emplace(Review{plan, automatic, interactive, draft_tokens, session_.transcript().size()});
    inspecting_ = false;
    journal_.event("preview", {{"automatic", automatic}, {"interactive", interactive},
        {"prefix", int(plan.prefix)}, {"kept", int(kept)},
        {"kept_rounds", int(plan.keep_rounds)}, {"estimated_input", double(plan.prompt)}});
    const auto older_count = plan.prefix - history.summarized;
    std::string title = automatic ? "Automatic compaction." : "Manual compaction.";
    if (!reason.empty()) title += " " + reason;
    notice(title + "\nSummarizing " + std::to_string(older_count) +
        (older_count == 1 ? " turn" : " turns") +
        (history.summarized ? " and the previous summary" : "") + ". Keeping " +
        std::to_string(kept) + (kept == 1 ? " recent turn." : " recent turns.") +
        (plan.keep_rounds ? " Keeping " + std::to_string(plan.keep_rounds) +
            " recent tool exchanges." : "") +
        "\nPreserving user messages, answered questions, skills and system instructions.");
    if (!steering.empty()) notice("Summary guidance\n" + steering);
    auto summary_input = summary_turns(history, plan.prefix, plan.keep_rounds);
    history.turns = summary_input;
    profile.max_tokens = 0;
    if (std::ranges::find(profile.levels, "off") != profile.levels.end()) profile.thinking = "off";
    try {
        launch(profile, history, policy.prompt, plan.prompt);
        summary_attempted_ = true;
    } catch (...) {
        journal_.event("summary_failed");
        review_.reset();
        throw;
    }
}

bool Controller::retry_summary(const std::string& steering) {
    if (!reviewing() || busy_) return false;
    try {
        compact(review_->automatic, review_->draft_tokens, steering);
        return true;
    } catch (const std::exception& e) {
        notice(e.what(), Kind::Error);
        return false;
    }
}

void Controller::discard_summary() {
    if (!reviewing()) return;
    if (busy_) return cancel();
    journal_.event("discard");
    review_.reset();
    resume_after_compaction_ = false;
    notice("Discarded. Context unchanged.");
}

void Controller::accept_summary() {
    if (!summary_ready()) return;
    const auto& plan = review_->plan;
    session_.replace_prefix(plan.prefix, plan.keep_rounds, std::move(review_->answer));
    schemas_counted_ = false;
    tokens_.recount(session_.history());
    journal_.event("accept", {{"prefix", int(plan.prefix)},
        {"keep_rounds", int(plan.keep_rounds)}, {"before_tokens", double(plan.before)},
        {"automatic", review_->automatic}, {"reviewed", review_->interactive},
        {"totals", usage_json(tokens_.current())}});
    review_.reset();
    notice("Compaction applied. Original transcript preserved.");
    if (std::exchange(resume_after_compaction_, false)) {
        try {
            if (!session_.can_continue_from_tool()) {
                notice("No retained tool result to continue from. Send a new instruction.", Kind::Error);
                return;
            }
            const auto prompt = tokens_.current().context.tokens + tool_context_tokens();
            if (prompt + settings_.current().max_tokens > settings_.current().context) {
                notice("Compacted context leaves no room to continue. Send a new instruction.", Kind::Error);
                return;
            }
            session_.begin_continuation();
            journal_.continuation(tokens_.current());
            summary_attempted_ = false;
            continue_turn(prompt);
            return;
        } catch (const std::exception& error) {
            notice(std::string("Could not resume after compaction. ") + error.what(), Kind::Error);
            return;
        }
    }
    check_budget();
    deliver_queued();
}

void Controller::finish_summary(bool success) {
    if (success) {
        try {
            const auto& plan = review_->plan;
            const auto after = check_summary(plan, review_->answer);
            review_->valid = true;
            const auto approximate = tokens_.current().context.estimated ? "~" : "";
            notice(std::string("Context ") + approximate + std::to_string(plan.before) +
                   " -> ~" + std::to_string(after) + " tokens.");
        } catch (const std::runtime_error& error) {
            notice(error.what(), Kind::Error);
        }
        if (review_->valid) {
            if (!review_->interactive) accept_summary();
            return;
        }
    } else notice("Compaction stopped. Context unchanged.");
    journal_.event("summary_failed");
    if (!review_->interactive || worker_.get_stop_token().stop_requested()) {
        review_.reset();
        resume_after_compaction_ = false;
    }
}
}
