#pragma once

#include "config/Settings.hpp"
#include "core/Tokens.hpp"

namespace keeb {
struct Plan {
    std::size_t prefix = 0, keep_rounds = 0;
    std::int64_t before = 0, retained = 0, prompt = 0;
    std::int64_t available = 0;
    bool retains_tool_result = false;
};

bool compaction_due(std::int64_t context, const Compaction& policy, const Profile& profile);
Plan plan_compaction(History history, std::int64_t active_tokens,
                     const Compaction& policy, const Profile& profile, std::int64_t draft_tokens = 0);
std::vector<Turn> summary_turns(History history, std::size_t prefix, std::size_t keep_rounds);
std::int64_t check_summary(const Plan& plan, const std::string& summary);
}
