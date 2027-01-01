#include "core/Tokens.hpp"
#include <algorithm>

namespace keeb {
namespace {
// Local approximation only. Templates and tokenizers differ across servers.
std::int64_t estimate(std::size_t bytes) {
    return static_cast<std::int64_t>((bytes + 3) / 4);
}

void add(Count& total, int measured, std::int64_t fallback) {
    total.tokens += measured >= 0 ? measured : fallback;
    total.estimated |= measured < 0;
}

}

std::int64_t message_tokens(std::string_view text) {
    return estimate(text.size()) + 4;
}

std::int64_t round_tokens(const Round& round) {
    std::int64_t count = 0;
    for (const auto& call : round.calls)
        if (!call.result.empty())
            count += 48 + estimate(call.arguments.size()) + estimate(call.result.size());
    return count ? count + message_tokens(round.text) +
                       (round.reasoning.empty() ? 0 : estimate(round.reasoning.size())) : 0;
}

std::int64_t turn_tokens(const Turn& turn) {
    if (turn.measured_tokens > 0) return turn.measured_tokens;
    auto count = turn.user.empty() ? 0 : message_tokens(turn.user);
    if (!turn.answer.empty() || !turn.reasoning.empty())
        count += message_tokens(turn.answer) + estimate(turn.reasoning.size());
    for (const auto& steer : turn.steering) count += message_tokens(steer.text);
    for (const auto& round : turn.rounds) count += round_tokens(round);
    return count;
}

void TurnMeter::request(const Turn& pending) {
    sent_ = {pending.rounds.size(), pending.steering.size()};
    if (!sent_.rounds && !sent_.steers) measured_ = 0;
}

void TurnMeter::measured(std::int64_t prompt, std::int64_t prior) {
    if (prompt <= prior) return;
    counted_ = sent_;
    measured_ = prompt - prior;
}

std::int64_t TurnMeter::interrupted_size(const Turn& pending) const {
    if (!measured_) return 0;
    auto total = measured_;
    for (auto i = counted_.rounds; i < pending.rounds.size(); ++i)
        total += round_tokens(pending.rounds[i]);
    for (auto i = counted_.steers; i < pending.steering.size(); ++i)
        total += message_tokens(pending.steering[i].text);
    if (!pending.reasoning.empty()) total += message_tokens("") + estimate(pending.reasoning.size());
    return total;
}

void InputUsage::add(const std::string& user) {
    ++users;
    user_tokens += message_tokens(user);
}

void InputUsage::add(const Round& question) {
    ++questions;
    question_tokens += round_tokens(question);
}

namespace {
InputUsage preserved_usage(History history) {
    InputUsage usage;
    for (const auto& input : history.inputs)
        std::visit([&](const auto& value) { usage.add(value); }, input);
    return usage;
}
}

InputUsage input_usage(History history) {
    auto usage = preserved_usage(history);
    for (const auto& turn : history.turns) {
        if (!turn.user.empty()) usage.add(turn.user);
        visit_inline_inputs(turn, 0, [&](const auto& input) { usage.add(input); });
    }
    return usage;
}

std::int64_t protected_tokens(History history) {
    std::int64_t total = 0;
    for (const auto& file : history.instructions) total += message_tokens(file.text);
    for (const auto& skill : history.skills) total += message_tokens(skill.text);
    return total + preserved_usage(history).total();
}

std::int64_t history_tokens(History history) {
    auto total = protected_tokens(history);
    for (const auto& turn : history.turns) total += turn_tokens(turn);
    return total;
}

void Tokens::begin(std::int64_t prompt, bool summarizing) {
    pending_context_.reset();
    tool_bytes_.reset();
    active_ = true;
    summarizing_ = summarizing;
    prompt_estimate_ = prompt;
    thinking_bytes_ = answer_bytes_ = 0;
}

void Tokens::append(Kind kind, std::string_view text) {
    if (kind == Kind::Thinking) thinking_bytes_ += text.size();
    if (kind == Kind::Answer) answer_bytes_ += text.size();
}

void Tokens::tool_fragment(std::size_t bytes) {
    tool_bytes_ = tool_bytes_.value_or(0) + bytes;
}

void Tokens::finish_calls(Usage usage, std::span<const Call> calls) {
    // Keep the committed baseline intact until the final answer. The same
    // pending estimate drives both the footer and space available for results.
    finish(usage);
    auto next = usage.prompt >= 0 ? usage.prompt : prompt_estimate_;
    next += estimate(answer_bytes_ + thinking_bytes_) + 4;
    for (const auto& call : calls) next += 48 + message_tokens(call.arguments);
    pending_context_ = next;
}

void Tokens::tool_result(std::string_view text) {
    pending_context_.value() += message_tokens(text);
}

void Tokens::resume_tools(std::int64_t catalog_delta) {
    pending_context_ = std::max<std::int64_t>(0, totals_.context.tokens + catalog_delta);
    active_ = false;
}

Totals Tokens::current() const {
    auto result = totals_;
    if (pending_context_) result.context = {*pending_context_, true};
    if (active_) {
        const auto visible = answer_bytes_ + thinking_bytes_ + tool_bytes_.value_or(0);
        add(result.sent, -1, prompt_estimate_);
        add(result.received, -1, estimate(visible));
        if (!summarizing_) result.context = {prompt_estimate_ + estimate(visible), true};
    }
    return result;
}

std::int64_t Tokens::finish(Usage usage, std::optional<History> prior) {
    active_ = false;
    const auto generated = thinking_bytes_ + answer_bytes_ + tool_bytes_.value_or(0);
    if (!prior && !generated && usage.prompt < 0 && usage.completion < 0)
        return 0;

    // Each request pays for the whole prompt. Exposed reasoning joins the
    // replayed assistant message; unexposed server reasoning does not.
    add(totals_.sent, usage.prompt, prompt_estimate_);
    add(totals_.received, usage.completion, estimate(generated));
    if (!prior) return 0;

    Count context;
    add(context, usage.prompt, prompt_estimate_);
    int replayed = usage.completion;
    if (!thinking_bytes_ && usage.reasoning > 0 && usage.reasoning <= usage.completion)
        replayed -= usage.reasoning;
    else if (usage.reasoning > usage.completion || (thinking_bytes_ && usage.reasoning < 0))
        replayed = -1;
    const auto fallback = estimate(answer_bytes_ + thinking_bytes_);
    add(context, replayed, fallback);
    if (thinking_bytes_ && usage.reasoning == 0 && usage.completion >= 0) {
        // An exposed trace absent from the server's reasoning count still
        // enters the next request. Count its text and mark the estimate.
        context.tokens += estimate(thinking_bytes_);
        context.estimated = true;
    }
    const auto previous = totals_.context;
    totals_.context = context;
    // The first report covers the whole prefix. Subtract its local estimate
    // so a recount with the same instructions reproduces the server total.
    if (previous.estimated && !prior->turns.empty()) return 0;
    if (context.estimated || context.tokens <= previous.tokens) return 0;
    return context.tokens - previous.tokens;
}

void Tokens::recount(History history) {
    const auto size = history_tokens(history);
    totals_.context = {size, size > 0};
}
}
