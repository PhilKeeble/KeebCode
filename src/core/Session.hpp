#pragma once

#include <span>
#include <optional>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace keeb {
enum class Kind { User, SentFromQueue, Steering, Thinking, Answer, Info, Error, Action, Output, Success, Failure, Diff, Mark };
struct Entry {
    Kind kind;
    std::string text;
};
struct Call {
    std::string id, name, arguments, result;
};
struct ShellDisplay {
    ShellDisplay() = default;
    explicit ShellDisplay(std::string_view command);
    std::string preview;
    std::optional<int> timeout{};
};
inline constexpr std::string_view shell_denied = "ERROR Shell command denied by user.";
// Ephemeral display only. Never use a preview for execution or serialization.
struct ToolPreview {
    std::string name, text;
    std::size_t bytes = 0;
    void append(std::string_view name_part, std::string_view arguments);
private:
    bool escaped_ = false;
};
struct Round {
    std::string text;
    std::vector<Call> calls;
    std::string reasoning{};
};
struct Steering {
    std::size_t after_rounds;
    std::string text;
};
struct InstructionFile {
    std::string name, text;
};
struct Skill {
    std::string name, text;
};
struct Turn {
    std::string user, answer;
    std::int64_t measured_tokens = 0;
    std::vector<Round> rounds{};
    std::vector<Steering> steering{};
    std::string reasoning{};
    bool loop_omitted = false; // Full stream stays in the transcript, outside model context.
};

// Short-lived read-only view. Only serialized requests cross the worker boundary.
struct History {
    std::span<const Turn> turns;
    std::span<const std::string> pins;
    bool summarized = false;
    std::span<const InstructionFile> instructions{};
    std::span<const Skill> skills{};
    std::size_t interrupted() const;
};

// Index of the final complete tool exchange, skipping wire-empty continuations.
std::optional<std::size_t> continuable_tool_turn(History history);

class Session {
public:
    Session() = default;
    Session(std::string personal, std::string workspace);
    const auto& instructions() const { return instructions_; }
    bool has_activity() const { return transcript_.size() > instructions_.size(); }
    void begin(std::string user, bool from_queue = false);
    void begin_continuation();
    void omit_looped_generation();
    bool pending_active() const { return pending_active_; }
    bool can_continue_from_tool() const;
    void activate(Skill skill);
    void steer(std::string text);
    void discard_partial_answer() { pending_.answer.clear(); pending_.reasoning.clear(); }
    void append(Kind kind, const std::string& text);
    void begin_round(std::vector<Call> calls);
    const Turn& pending() const { return pending_; }
    void result(std::size_t index, std::string text);
    void finish(bool completed, std::int64_t measured_tokens = 0);
    Turn take_interrupted();
    void restore_turn(std::size_t index, Turn turn);
    void reset_measurements();
    void notice(std::string text, Kind kind = Kind::Info);
    ShellDisplay show_call(const Call& call);
    void show_result(const std::string& name, Kind kind, const std::string& result);
    void pin(std::string text);
    void replace_prefix(std::size_t count, std::size_t keep_rounds, std::string summary);
    History history() const { return {turns_, pins_, summarized_, instructions_, skills_}; }
    const auto& transcript() const { return transcript_; }
private:
    std::vector<InstructionFile> instructions_;
    std::string new_tags_;
    std::vector<Skill> skills_;
    std::vector<Turn> turns_;
    std::vector<std::string> pins_;
    bool summarized_ = false;
    std::vector<Entry> transcript_;
    Turn pending_;
    bool pending_active_ = false;
};
}
