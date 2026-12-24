#include "core/LoopDetector.hpp"
#include "data/Json.hpp"
#include <algorithm>
#include <unordered_set>

namespace keeb {
namespace {
constexpr std::size_t tail_limit = 16 * 1024;

std::size_t copies_needed(std::size_t size) {
    if (size <= 8) return std::max<std::size_t>(8, (64 + size - 1) / size);
    if (size <= 64) return std::max<std::size_t>(4, (128 + size - 1) / size);
    return size <= 512 ? 3 : 2;
}

// Check exact suffix cycles over several scales. SSE fragments do not define
// the pattern boundary, so only the assembled bytes are examined.
std::size_t repeated_period(std::string_view text) {
    const auto max_period = std::min<std::size_t>(4096, text.size() / 2);
    for (std::size_t size = 1; size <= max_period; ++size) {
        const auto copies = copies_needed(size);
        const auto span = copies * size;
        if (span > text.size()) continue;
        const auto unit = text.substr(text.size() - size);
        bool equal = true;
        for (std::size_t offset = size; offset < span; offset += size) {
            if (text.substr(text.size() - offset - size, size) != unit) {
                equal = false;
                break;
            }
        }
        if (equal) return size;
    }
    return 0;
}

// A long paragraph need not repeat in full before it becomes suspicious.
// Match an overlapping ~256-token tail against an earlier nonoverlapping
// window; a further matching tail confirms that the repetition continues.
bool repeated_window(std::string_view text) {
    constexpr std::size_t window = 1024;
    if (text.size() < 2 * window) return false;
    const auto tail = text.substr(text.size() - window);
    const auto prior = text.substr(0, text.size() - window);
    const auto match = prior.find(tail);
    return match != prior.npos && match <= text.size() - 2 * window;
}

// Reasoning can shuffle a small set of phrases without ever repeating a
// fixed byte sequence. Blank-line-separated thoughts make that measurable.
bool low_novelty_phrases(std::string_view text) {
    std::vector<std::string_view> phrases;
    auto end = text.rfind("\n\n");
    while (end != text.npos && phrases.size() < 32) {
        const auto previous = end ? text.rfind("\n\n", end - 1) : text.npos;
        auto phrase = text.substr(previous == text.npos ? 0 : previous + 2,
                                  end - (previous == text.npos ? 0 : previous + 2));
        const auto first = phrase.find_first_not_of(" \t\r\n");
        if (first != phrase.npos) {
            phrase.remove_prefix(first);
            phrase.remove_suffix(phrase.size() - phrase.find_last_not_of(" \t\r\n") - 1);
            phrases.push_back(phrase);
        }
        end = previous;
    }
    if (phrases.size() < 32) return false;
    std::unordered_set<std::string_view> distinct(phrases.begin(), phrases.end());
    if (distinct.size() > 12) return false;
    std::unordered_set<std::string_view> older(phrases.begin() + 12, phrases.end());
    int repeated = 0;
    for (std::size_t i = 0; i < 12; ++i) repeated += older.contains(phrases[i]);
    return repeated >= 10;
}

std::string canonical(std::string_view arguments) {
    try { return Json::parse(arguments).dump(); }
    catch (const std::exception&) { return std::string(arguments); }
}

bool repeat_blocks(const std::vector<std::string>& items, std::size_t period, std::size_t count) {
    if (items.size() < period * count) return false;
    const auto end = items.size();
    for (std::size_t block = 1; block < count; ++block)
        for (std::size_t i = 0; i < period; ++i)
            if (items[end - period + i] != items[end - (block + 1) * period + i]) return false;
    return true;
}
}

void LoopDetector::begin_generation() {
    current_reasoning_.clear();
    reasoning_tail_.clear();
    repetition_started_.reset();
    total_reasoning_bytes_ = 0;
}

LoopLevel LoopDetector::reasoning(std::string_view part) {
    if (part.empty()) return LoopLevel::None;
    current_reasoning_ += part;
    LoopLevel strongest = LoopLevel::None;
    // Provider deltas can contain the whole loop. Observe them in bounded
    // pieces so warning and confirmation do not depend on SSE boundaries.
    for (std::size_t offset = 0; offset < part.size(); offset += 256) {
        const auto piece = part.substr(offset, 256);
        reasoning_tail_ += piece;
        total_reasoning_bytes_ += piece.size();
        if (reasoning_tail_.size() > tail_limit)
            reasoning_tail_.erase(0, reasoning_tail_.size() - tail_limit);
        const auto period = repeated_period(reasoning_tail_);
        const auto long_repeat = !period && repeated_window(reasoning_tail_);
        const auto phrase_repeat = !period && !long_repeat && low_novelty_phrases(reasoning_tail_);
        if (!period && !long_repeat && !phrase_repeat) {
            repetition_started_.reset();
            continue;
        }
        if (!repetition_started_) {
            repetition_started_ = total_reasoning_bytes_;
            strongest = LoopLevel::Detected;
            continue;
        }
        const auto needed = long_repeat || phrase_repeat ? 256 :
            std::max<std::size_t>(32, std::min<std::size_t>(period, 256));
        if (total_reasoning_bytes_ - *repetition_started_ >= needed)
            strongest = LoopLevel::Persistent;
        else if (strongest == LoopLevel::None) strongest = LoopLevel::Detected;
    }
    return strongest;
}

LoopLevel LoopDetector::finish_reasoning() {
    if (current_reasoning_.size() < 128) {
        previous_reasoning_.clear();
        repeated_generations_ = 0;
        return LoopLevel::None;
    }
    if (current_reasoning_ == previous_reasoning_) ++repeated_generations_;
    else {
        previous_reasoning_ = std::move(current_reasoning_);
        repeated_generations_ = 1;
    }
    return repeated_generations_ >= 4 ? LoopLevel::Persistent :
           repeated_generations_ == 3 ? LoopLevel::Detected : LoopLevel::None;
}

LoopLevel LoopDetector::tool(std::string_view name, std::string_view arguments,
                             std::string_view result, bool success) {
    const bool side_effecting = name == "shell" || name == "write" || name == "edit";
    if ((side_effecting && success) || name == "ask_user") {
        recent_tools_.clear();
        return LoopLevel::None;
    }
    std::string signature(name);
    signature += '\0';
    signature += canonical(arguments);
    signature += '\0';
    signature += success ? '1' : '0';
    signature += result;
    recent_tools_.push_back(std::move(signature));
    if (recent_tools_.size() > 16) recent_tools_.erase(recent_tools_.begin());
    for (std::size_t period = 1; period <= 4; ++period) {
        if (repeat_blocks(recent_tools_, period, 4)) return LoopLevel::Persistent;
        if (repeat_blocks(recent_tools_, period, 3)) return LoopLevel::Detected;
    }
    return LoopLevel::None;
}

void LoopDetector::reset() { *this = {}; }
}
