#pragma once

#include "core/Session.hpp"
#include <cstdint>
#include <optional>
#include <string_view>

namespace keeb {
// Negative fields mean the server did not supply a count.
struct Usage {
    int prompt = -1, completion = -1, reasoning = -1;
    std::string finish_reason{};
};

struct Count {
    std::int64_t tokens = 0;
    bool estimated = false;
};

struct Totals {
    Count sent, received, context;
};

std::int64_t message_tokens(std::string_view text);
std::int64_t round_tokens(const Round& round);
std::int64_t turn_tokens(const Turn& turn);
struct InputUsage {
    std::size_t users = 0, questions = 0;
    std::int64_t user_tokens = 0, question_tokens = 0;
    void add(const std::string& user);
    void add(const Round& question);
    std::int64_t total() const { return user_tokens + question_tokens; }
};
InputUsage input_usage(History history);
std::int64_t protected_tokens(History history);
std::int64_t history_tokens(History history);

// Estimate only the exchanges since the last server-measured prompt.
class TurnMeter {
public:
    void request(const Turn& pending);
    void measured(std::int64_t prompt, std::int64_t prior);
    std::int64_t interrupted_size(const Turn& pending) const;
private:
    struct Cursor { std::size_t rounds = 0, steers = 0; };
    Cursor sent_, counted_;
    std::int64_t measured_ = 0;
};

class Tokens {
public:
    void begin(std::int64_t prompt, bool summarizing = false);
    void append(Kind kind, std::string_view text);
    void tool_fragment(std::size_t bytes);
    bool preparing_tool() const { return active_ && tool_bytes_.has_value(); }
    std::int64_t prompt_estimate() const { return prompt_estimate_; }
    std::int64_t committed_context() const { return totals_.context.tokens; }
    void finish_calls(Usage usage, std::span<const Call> calls);
    void tool_result(std::string_view text);
    void abort_tools() { pending_context_.reset(); }
    // A saved unanswered ask_user call has no result yet, but keeps the
    // request's measured context until its answer completes the exchange.
    void resume_tools(std::int64_t catalog_delta = 0);
    // Pass prior history only when committing a completed turn.
    std::int64_t finish(Usage usage, std::optional<History> prior = std::nullopt);
    void recount(History history);
    Totals current() const;
    void restore(Totals totals) { totals_ = totals; }

private:
    Totals totals_;
    bool active_ = false, summarizing_ = false;
    std::int64_t prompt_estimate_ = 0;
    std::size_t thinking_bytes_ = 0, answer_bytes_ = 0;
    std::optional<std::size_t> tool_bytes_;
    std::optional<std::int64_t> pending_context_;
};
}
