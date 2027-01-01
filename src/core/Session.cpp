#include "core/Session.hpp"
#include "core/Tokens.hpp"
#include "data/Json.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <stdexcept>
#include <utility>

namespace keeb {
namespace {
// Show control characters that would otherwise disappear or reorder the
// command. Keep hard line breaks and never change the executable arguments.
std::string visible_command(std::string_view command) {
    std::string text;
    for (std::size_t i = 0; i < command.size();) {
        const auto start = i;
        const auto cp = next_codepoint(command, i);
        if ((cp < 32 && cp != '\n') || (cp >= 127 && cp <= 159) || cp == 0x061c ||
            (cp >= 0x200b && cp <= 0x200f) || (cp >= 0x2028 && cp <= 0x202e) ||
            (cp >= 0x2060 && cp <= 0x206f) || cp == 0xfeff) {
            text += "\\u";
            for (int shift = 12; shift >= 0; shift -= 4)
                text += "0123456789abcdef"[(cp >> shift) & 15];
        } else text += command.substr(start, i - start);
    }
    return text;
}
}

std::size_t History::interrupted() const {
    return std::ranges::count_if(turns, [](const Turn& t) { return t.answer.empty(); });
}

void ToolPreview::append(std::string_view name_part, std::string_view arguments) {
    name += name_part;
    bytes += arguments.size();
    // Show code as it arrives, even when an escape straddles two SSE events.
    // Preserve other escapes verbatim until the full JSON can be parsed.
    for (char c : arguments) {
        if (!escaped_) {
            if (c == '\\') escaped_ = true;
            else text += c;
            continue;
        }
        escaped_ = false;
        switch (c) {
            case 'n': text += '\n'; break;
            case 't': text += '\t'; break;
            case 'r': text += '\r'; break;
            case '"': case '\\': case '/': text += c; break;
            default: text += '\\'; text += c;
        }
    }
}

Session::Session(std::string personal, std::string workspace) {
    // The live session and replay share the same protected message order.
    if (!personal.empty()) instructions_.push_back({"SYSTEM.md", std::move(personal)});
    if (!workspace.empty()) instructions_.push_back({"AGENTS.md", std::move(workspace)});
    for (const auto& file : instructions_)
        notice("Loaded " + file.name + " as system (~" + std::to_string(message_tokens(file.text)) +
               " tokens). F2 to inspect.");
}

void Session::activate(Skill skill) {
    new_tags_ += "[" + skill.name + "] ";
    skills_.push_back(std::move(skill));
}

void Session::begin(std::string user, bool from_queue) {
    pending_ = {user, {}};
    pending_active_ = true;
    if (!new_tags_.empty()) user.insert(0, new_tags_);
    new_tags_.clear();
    notice(std::move(user), from_queue ? Kind::SentFromQueue : Kind::User);
}

void Session::begin_continuation() {
    if (pending_active_ || (!can_continue_from_tool() &&
        (turns_.empty() || !turns_.back().loop_omitted || !turns_.back().answer.empty())))
        throw std::logic_error("No completed tool exchange to continue.");
    pending_ = {};
    pending_active_ = true;
}

void Session::omit_looped_generation() {
    if (!pending_active_) throw std::logic_error("No active looped generation.");
    // The journal and transcript retain the full stream for local inspection.
    // Only this unfinished generation is omitted from subsequent requests.
    pending_.answer.clear();
    pending_.reasoning.clear();
    pending_.loop_omitted = true;
}

std::optional<std::size_t> continuable_tool_turn(History history) {
    for (std::size_t index = history.turns.size(); index > 0; --index) {
        const auto& turn = history.turns[index - 1];
        // A checkpoint after a loop retry can save an empty continuation
        // turn. It contributes no wire messages, so look past it.
        if (turn.user.empty() && turn.answer.empty() && turn.reasoning.empty() &&
            turn.rounds.empty() && turn.steering.empty()) continue;
        if (turn.rounds.empty() ||
            (!turn.answer.empty() && !(history.summarized && index == 1))) return std::nullopt;
        const auto& calls = turn.rounds.back().calls;
        if (!calls.empty() && std::ranges::all_of(calls,
            [](const Call& call) { return !call.result.empty(); })) return index - 1;
        return std::nullopt;
    }
    return std::nullopt;
}

bool Session::can_continue_from_tool() const {
    return continuable_tool_turn(history()).has_value();
}

void Session::steer(std::string text) {
    if (!pending_active_) throw std::logic_error("No active turn to steer.");
    // An in-flight batch already has a round. Insert only after all its results.
    pending_.steering.push_back({pending_.rounds.size(), text});
    notice(std::move(text), Kind::Steering);
}

void Session::append(Kind kind, const std::string& text) {
    if (pending_active_ && kind == Kind::Answer) pending_.answer += text;
    if (pending_active_ && kind == Kind::Thinking) pending_.reasoning += text;
    if (!transcript_.empty() && transcript_.back().kind == kind)
        transcript_.back().text += text;
    else notice(text, kind);
}

void Session::begin_round(std::vector<Call> calls) {
    pending_.rounds.push_back({std::exchange(pending_.answer, {}), std::move(calls),
                               std::exchange(pending_.reasoning, {})});
}

void Session::result(std::size_t index, std::string text, bool success) {
    auto& round = pending_.rounds.back();
    auto& call = round.calls.at(index);
    // Only answer_question can complete a standalone ask_user successfully.
    // Use the same recorded outcome on replay without reparsing the answer.
    round.answered_question = success && round.calls.size() == 1 &&
                              call.name == "ask_user" && !text.empty();
    call.result = std::move(text);
}

Turn Session::take_interrupted() {
    auto turn = std::exchange(pending_, {});
    pending_active_ = false;
    turn.answer.clear();
    // Calls run sequentially. Only the last batch can have a suffix without
    // results. Never replay those calls or invent placeholder responses.
    if (!turn.rounds.empty()) {
        auto& calls = turn.rounds.back().calls;
        while (!calls.empty() && calls.back().result.empty()) calls.pop_back();
        if (calls.empty()) {
            turn.rounds.pop_back();
            for (auto& steer : turn.steering)
                steer.after_rounds = std::min(steer.after_rounds, turn.rounds.size());
        }
    }
    return turn;
}

void Session::restore_turn(std::size_t index, Turn turn) {
    if (index > turns_.size()) throw std::runtime_error("Invalid snapshot position");
    turns_.insert(turns_.begin() + index, std::move(turn));
}

void Session::finish(bool completed, std::int64_t measured_tokens) {
    if (!pending_active_) return;
    auto turn = completed ? std::exchange(pending_, {}) : take_interrupted();
    pending_active_ = false;
    turn.measured_tokens = measured_tokens;
    turns_.push_back(std::move(turn));
}

void Session::reset_measurements() {
    for (auto& turn : turns_) turn.measured_tokens = 0;
}

void Session::notice(std::string text, Kind kind) {
    transcript_.push_back({kind, std::move(text)});
}

ShellDisplay::ShellDisplay(std::string_view command) {
    // Only the running status line is shortened. Its phone snapshot must
    // remain valid UTF-8 even when the boundary falls inside a character.
    auto end = std::min<std::size_t>(256, command.size());
    while (end && end < command.size() && (command[end] & 0xc0) == 0x80) --end;
    preview = command.substr(0, end);
}

ShellDisplay Session::show_call(const Call& call) {
    ShellDisplay display;
    auto args = call.arguments;
    if (call.name == "shell") {
        try {
            const auto params = Json::parse(args);
            auto line = visible_command(params.at("command").string());
            display = ShellDisplay(line);
            if (params.contains("timeout_seconds")) {
                display.timeout = params.at("timeout_seconds").integer();
                line = "[timeout " + std::to_string(*display.timeout) + "s]  " + line;
            }
            args = std::move(line);
        }
        catch (const std::exception&) {} // Keep malformed calls visible.
    }
    notice("TOOL  " + call.name + "  " + args, Kind::Action);
    return display;
}

void Session::show_result(const std::string& name, Kind kind, const std::string& result) {
    if (name == "shell" && result.starts_with(shell_denied))
        return notice(name + "  " + result, kind);
    const auto split = result.find('\n');
    if (name != "shell" && name != "LOCAL" && split != result.npos)
        notice(result.substr(split+1), Kind::Output);
    notice(name + "  " + result.substr(0, split), kind);
}

void Session::restore_input(std::string text) {
    inputs_.emplace_back(std::move(text));
}

void Session::replace_prefix(std::size_t count, std::size_t keep_rounds, std::string summary) {
    if (!count || count > turns_.size() || summary.empty() ||
        keep_rounds > turns_[count - 1].rounds.size())
        throw std::logic_error("Invalid summary replacement");
    // The original task stays at the head of the first turn. Only transfer
    // newly compacted inputs. Retained exchanges replay in their original turns.
    for (std::size_t i = 0; i < count; ++i) {
        auto& turn = turns_[i];
        const auto kept = i + 1 == count ? keep_rounds : 0;
        if (i && !turn.user.empty() && (!kept || kept < turn.rounds.size()))
            inputs_.emplace_back(std::exchange(turn.user, {}));
        visit_inline_inputs(turn, kept,
            [this](auto& input) { inputs_.emplace_back(std::move(input)); });
    }
    turns_.front().answer = std::move(summary);
    turns_.front().reasoning.clear();
    turns_.front().loop_omitted = false;
    if (keep_rounds) {
        auto& boundary = turns_[count - 1];
        const auto drop = boundary.rounds.size() - keep_rounds;
        boundary.rounds.erase(boundary.rounds.begin(), boundary.rounds.begin() +
                              static_cast<std::ptrdiff_t>(drop));
        std::erase_if(boundary.steering, [drop](const Steering& steer) {
            return steer.after_rounds < drop;
        });
        for (auto& steer : boundary.steering) steer.after_rounds -= drop;
        boundary.measured_tokens = 0;
    }
    if (count > 1 || !keep_rounds) {
        turns_.front().rounds.clear();
        turns_.front().steering.clear();
    }
    turns_.front().measured_tokens = 0;
    turns_.erase(turns_.begin() + 1, turns_.begin() +
                 static_cast<std::ptrdiff_t>(count - (keep_rounds && count > 1 ? 1 : 0)));
    summarized_ = true;
}
}
