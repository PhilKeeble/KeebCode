#pragma once

#include "providers/Chat.hpp"
#include "history/Replay.hpp"
#include "core/Compaction.hpp"
#include "core/LoopDetector.hpp"
#include "core/MessageQueue.hpp"
#include "core/Skills.hpp"
#include "tools/Tools.hpp"
#include "tools/Registry.hpp"
#include "host/Process.hpp"
#include "mcp/Client.hpp"
#include <filesystem>
#include <mutex>
#include <optional>
#include <thread>

namespace keeb {
class Controller {
public:
    Controller(std::filesystem::path directory, Settings settings);
    ~Controller();
    struct Browser {
        std::vector<Listing> items;
        int selected = 0, request = 0;
        std::optional<Replay> view;
        std::string body, error;
    };
    const auto& browser() const { return browser_; }
    enum class Browse { Back, Open, Move, Inspect, Resume };
    void browse(Browse action, int step = 0);
    bool send(const std::string& line);
    bool can_switch_model() const { return !busy_ && !review_ && !question_; }
    void select_model(const std::string& id);
    std::vector<std::string> skill_names() const;
    void toggle_skill(const std::string& name);
    void drop_skill() { if (!staged_.empty()) staged_.pop_back(); }
    const auto& staged() const { return staged_; }
    auto active_skills() const { return session_.history().skills; }
    void cycle();
    void cycle_mode();
    const char* mode_name() const { return mode_ == Mode::Plan ? "Plan" : "Execute"; }
    const char* activity_name() const { return mode_ == Mode::Plan ? "Planning" : "Executing"; }
    bool drain();
    void run_queued();
    void cancel();
    void stop_for_exit();
    void local_status(std::string text) { session_.notice(std::move(text)); }
    void input_error(const std::string& message) { notice(message, Kind::Error); }
    void inspect() { inspecting_ = !inspecting_; }
    bool inspecting() const { return inspecting_; }
    bool busy() const { return busy_; }
    bool approvals_enabled() const { return approvals_enabled_; }
    std::optional<std::size_t> approval_row() const {
        return execution_ ? execution_->approval_row : std::nullopt;
    }
    bool decide_shell(bool approve, const std::string& reason = {});
    const std::optional<std::string>& waiting_question() const { return question_; }
    bool zword_active() const { return bool(zword_); }
    bool web_active() const { return web_enabled_ && has_web_tools(settings_.tools); }
    bool executing() const { return execution_.has_value(); }
    std::string activity_status(int width) const;
    std::span<const std::string> queue() const {
        return browser_ && browser_->view ? browser_->view->queued.items() : queued_messages_.items();
    }
    std::optional<std::size_t> queue_edit() const { return queue_edit_; }
    bool delivery_deferred() const { return delivery_deferred_; }
    void edit_queued(std::size_t index);
    void finish_queue_edit(const std::string* replacement);
    bool loop_detected() const { return loop_detected_; }
    bool preparing_tool() const { return tokens_.preparing_tool(); }
    const auto& previews() const { return previews_; }
    bool reviewing() const { return review_ && review_->interactive; }
    bool compacting() const { return review_ && busy_; }
    bool summary_ready() const { return review_ && !busy_ && review_->valid; }
    void accept_summary();
    void discard_summary();
    bool retry_summary(const std::string& steering = {});
    const auto& settings() const { return settings_; }
    std::span<const Entry> transcript() const {
        if (browser_ && browser_->view) return browser_->view->session.transcript();
        std::span<const Entry> entries = session_.transcript();
        return reviewing() ? entries.subspan(review_->first_entry) : entries;
    }
    auto request_number() const { return request_number_; }
    const auto& request() const { return request_; }
    const auto& instructions() const { return session_.instructions(); }
    std::string status(int width) const;

private:
    struct Update {
        Kind kind;
        std::string text;
        bool final = false;
        Usage usage{};
        bool length_limit = false;
        std::vector<Call> calls{};
        int first = -1, answer = -1, duration = 0;
        std::optional<ToolFragment> fragment{};
        std::unique_ptr<mcp::Client> connected_mcp{};
        std::optional<SearchProgress> search{};
    };
    SkillCatalog load_catalog(const ToolSettings& tools) const;
    void select_turn_tools();
    Json::Array turn_definitions() const;
    std::int64_t tool_context_tokens() const;
    void begin_history();
    void resume_history(Replay& saved);
    void record_state(bool reset = false);
    void notice(std::string text, Kind kind = Kind::Info);
    void post(Update update);
    void command(const std::string& line);
    void toggle_zword();
    bool start(const std::string& line);
    void queue_message(const std::string& line);
    void deliver_queued();
    void mark_loop(std::string_view reason);
    void recover_loop();
    void continue_turn(std::int64_t prompt);
    void finish_generation(Update update);
    void launch(Profile profile, History history, const std::string& user,
                std::int64_t prompt, const Turn* pending = nullptr);
    void begin_tools(std::vector<Call> calls);
    void local_command(const std::string& line);
    void next_tool();
    void finish_tool(Update update, bool cancelled);
    bool answer_question(const std::string& answer);
    void abort_turn(const std::string& reason);
    bool checkpoint_for_compaction(const std::string& reason);
    void recover_exhausted_turn(const std::string& reason);
    void compact(bool automatic, std::int64_t draft_tokens = 0, const std::string& steering = {},
                 const std::string& reason = {});
    bool auto_compact(const std::string& reason, std::int64_t draft_tokens = 0);
    void finish_summary(bool success);
    void check_budget(bool allow_automatic = true);
    void reset_measurements();
    struct Review {
        Plan plan;
        bool automatic, interactive;
        std::int64_t draft_tokens;
        std::size_t first_entry;
        std::string answer{};
        bool valid = false;
    };
    std::optional<Review> review_;
    struct Execution {
        Call call;
        std::size_t limit;
        ShellDisplay display{};
        ShellProcess process{};
        bool queued = true;
        std::optional<std::size_t> approval_row{};
        SearchProgress search{};
    };
    struct Job {
        ShellProcess process;
        std::filesystem::path log;
        Steady::time_point started;
    };
    std::vector<Job> jobs_;
    bool update_jobs();
    void job_notice(const Job& job, std::string text, Kind kind = Kind::Info);
    void stop_jobs();
    int displayed_seconds_ = -1;
    std::optional<Execution> execution_;
    bool approvals_enabled_ = true;
    std::optional<std::string> question_;
    bool invalid_question_batch_ = false;
    std::vector<ToolPreview> previews_;
    std::size_t call_index_ = 0, request_number_ = 0;
    bool schemas_counted_ = false;
    std::filesystem::path directory_;
    Settings settings_;
    Journal journal_;
    std::vector<std::size_t> initial_notices_;
    std::optional<Browser> browser_;
    Steady::time_point tool_started_;
    Mode mode_ = Mode::Execute;
    ToolSettings turn_tools_;
    Json::Array turn_mcp_definitions_;
    std::unique_ptr<mcp::Client> zword_;
    bool connecting_zword_ = false;
    bool web_enabled_ = true;
    web::State web_;
    Session session_;
    SkillCatalog catalog_;
    std::vector<Skill> staged_;
    std::string request_;
    TurnMeter turn_meter_;
    MessageQueue queued_messages_;
    std::optional<std::size_t> queue_edit_;
    bool delivery_deferred_ = false;
    LoopDetector loop_detector_;
    bool loop_detected_ = false, loop_interruption_ = false;
    bool tool_loop_persistent_ = false, loop_recovery_used_ = false;
    bool summary_attempted_ = false;
    bool resume_after_compaction_ = false;
    bool busy_ = false, inspecting_ = false, shutting_down_ = false;
    Tokens tokens_;
    std::mutex mutex_;
    std::vector<Update> updates_;
    std::jthread worker_; // Joins before the event queue is destroyed.
};
}
