#include "core/Compaction.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
bool compaction_due(std::int64_t context, const Compaction& policy, const Profile& profile) {
    return policy.enabled && context * 100 >= 1LL * profile.context * policy.trigger;
}

Plan plan_compaction(History history, std::int64_t active_tokens,
                     const Compaction& policy, const Profile& profile, std::int64_t draft_tokens) {
    if (!policy.enabled) throw std::runtime_error("Compaction is disabled.");
    if (policy.prompt.find_first_not_of(" \t\r\n") == std::string::npos)
        throw std::runtime_error("Set prompts.compaction in settings.toml first.");

    Plan plan;
    plan.prefix = history.turns.size();
    std::int64_t recent = 0;
    const auto keep = active_tokens * policy.recent_percent / 100;
    // Leave at least one new turn to summarize, even after a previous handoff.
    const std::size_t minimum = history.summarized ? 2 : 1;
    if (plan.prefix < minimum)
        throw std::runtime_error("No new conversation to compact.");
    while (plan.prefix > minimum) {
        const auto cost = turn_tokens(history.turns[plan.prefix - 1]);
        if (recent + cost > keep) break;
        recent += cost;
        --plan.prefix;
    }

    // A long tool task is one turn. Retain its newest complete exchanges
    // within the same recent-token budget instead of summarizing all of them.
    const auto& boundary = history.turns[plan.prefix - 1];
    std::int64_t recent_rounds = 0;
    if (boundary.answer.empty() && !boundary.rounds.empty()) {
        // If the original task is the only older turn, leave at least one
        // exchange for the summary. Other older turns provide that material.
        const auto max_keep = boundary.rounds.size() - (plan.prefix == 1 ? 1u : 0u);
        for (std::size_t count = 1; count <= max_keep; ++count) {
            const auto first = boundary.rounds.size() - count;
            std::int64_t candidate = 0;
            for (auto i = first; i < boundary.rounds.size(); ++i)
                candidate += round_tokens(boundary.rounds[i]);
            for (const auto& steer : boundary.steering)
                if (steer.after_rounds >= first) candidate += message_tokens(steer.text);
            // A continuation needs one complete batch, even when it contains
            // several calls or exceeds the preferred recent-history share.
            if (count > 1 && recent + candidate > keep) break;
            plan.keep_rounds = count;
            recent_rounds = candidate;
        }
    }

    if (const auto source = continuable_tool_turn(history))
        plan.retains_tool_result = *source >= plan.prefix ||
            (*source + 1 == plan.prefix && plan.keep_rounds > 0);

    plan.before = active_tokens;
    // Use exactly the same selection as Session::replace_prefix. User text
    // in a split turn also goes to the summarizer, unlike the recent rounds.
    InputUsage retained;
    for (std::size_t i = 0; i < plan.prefix; ++i) {
        const auto& turn = history.turns[i];
        if (!turn.user.empty()) retained.add(turn.user);
        visit_inline_inputs(turn, i + 1 == plan.prefix ? plan.keep_rounds : 0,
            [&](const auto& input) { retained.add(input); });
    }
    plan.retained = recent + recent_rounds + protected_tokens(history) + retained.total();
    // Keep the latest usage as a baseline. Guard both sides when a byte
    // estimate differs substantially from the server's chat template.
    const auto estimated = history_tokens(history);
    plan.prompt = std::max(estimated, plan.before) - recent - recent_rounds +
                  message_tokens(policy.prompt) + 4;

    if (plan.prompt >= profile.context)
        throw std::runtime_error("Summary request would exceed the context window.");
    // Keep the unsent draft and normal reply allowance out of the summary.
    plan.available = profile.context - profile.max_tokens - draft_tokens;
    if (plan.retained + 4 >= std::min(plan.before, plan.available))
        throw std::runtime_error("No room to reduce context while preserving the protected messages.");
    return plan;
}

std::vector<Turn> summary_turns(History history, std::size_t prefix, std::size_t keep_rounds) {
    if (!prefix || prefix > history.turns.size() ||
        keep_rounds > history.turns[prefix - 1].rounds.size())
        throw std::runtime_error("Invalid summary boundary.");
    std::vector<Turn> older(history.turns.begin(), history.turns.begin() +
                           static_cast<std::ptrdiff_t>(prefix));
    if (keep_rounds) {
        auto& boundary = older.back();
        const auto first = boundary.rounds.size() - keep_rounds;
        boundary.rounds.erase(boundary.rounds.begin() + static_cast<std::ptrdiff_t>(first),
                              boundary.rounds.end());
        std::erase_if(boundary.steering, [first](const Steering& steer) {
            return steer.after_rounds >= first;
        });
    }
    return older;
}

std::int64_t check_summary(const Plan& plan, const std::string& summary) {
    const auto after = plan.retained + message_tokens(summary);
    if (summary.find_first_not_of(" \t\r\n") == std::string::npos ||
        after >= plan.before || after > plan.available)
        throw std::runtime_error("Empty or oversized summary. Context unchanged.");
    return after;
}
}
