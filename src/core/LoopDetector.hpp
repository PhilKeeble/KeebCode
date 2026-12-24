#pragma once
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace keeb {
enum class LoopLevel { None, Detected, Persistent };

// Local observation only. It never changes a model request or a tool result.
class LoopDetector {
public:
    void begin_generation();
    LoopLevel reasoning(std::string_view part);
    LoopLevel finish_reasoning();
    LoopLevel tool(std::string_view name, std::string_view arguments,
                   std::string_view result, bool success);
    void reset();

private:
    std::string current_reasoning_;
    std::string reasoning_tail_;
    std::string previous_reasoning_;
    std::vector<std::string> recent_tools_;
    std::optional<std::size_t> repetition_started_;
    std::size_t total_reasoning_bytes_ = 0;
    int repeated_generations_ = 0;
};
}
