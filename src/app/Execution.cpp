#include "app/Controller.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <chrono>
#include <stdexcept>

namespace keeb {
void Controller::local_command(const std::string& line) {
    session_.notice("LOCAL  !" + line, Kind::Action);
    tool_started_ = Steady::now();
    execution_ = Execution{{{}, "shell", line, {}}, 0, ShellDisplay(line)};
    busy_ = true;
}

void Controller::abort_turn(const std::string& reason) {
    tokens_.abort_tools();
    execution_.reset();
    busy_ = false;
    if (loop_interruption_) {
        session_.omit_looped_generation();
        journal_.event("loop_omitted");
    }
    const auto retained = turn_meter_.interrupted_size(session_.pending());
    session_.finish(false, retained);
    schemas_counted_ = false;
    summary_attempted_ = false;
    tokens_.recount(session_.history());
    journal_.end_turn(false, retained, tokens_.current());
    notice(reason + " Context retained. File changes remain.", Kind::Failure);
    tool_loop_persistent_ = false;
    if (loop_interruption_) {
        loop_interruption_ = false;
        recover_loop();
    } else deliver_queued();
}

void Controller::begin_tools(std::vector<Call> calls) {
    const auto& options = turn_tools_;
    if (options.enabled.empty() && turn_mcp_definitions_.empty())
        return abort_turn("Tools disabled. Nothing executed.");

    invalid_question_batch_ = calls.size() != 1 && std::ranges::any_of(calls,
        [](const Call& call) { return call.name == "ask_user"; });
    Json::Array batch;
    for (const auto& call : calls)
        batch.emplace_back(Json::Object{{"id", call.id}, {"name", call.name}, {"arguments", call.arguments}});
    journal_.event("tool_batch", {{"calls", std::move(batch)}});
    session_.begin_round(std::move(calls));
    call_index_ = 0;
    next_tool();
}

void Controller::next_tool() {
    const auto& pending = session_.pending();
    const auto& calls = pending.rounds.back().calls;
    const auto& p = settings_.current();
    const auto prompt = tokens_.current().context.tokens;
    if (call_index_ == calls.size()) {
        if (tool_loop_persistent_) {
            loop_interruption_ = true;
            return abort_turn("Repeated tool work interrupted.");
        }
        if (compaction_due(prompt, settings_.compaction, p) &&
            checkpoint_for_compaction("Context threshold reached during tool work.")) return;
        return continue_turn(prompt);
    }
    auto& call = calls[call_index_];
    // Skill files are indivisible. Account for the actual result and check
    // the model window before continuation, including after compaction.
    auto limit = std::string{}.max_size();
    if (call.name != "read_skill") {
        const auto room = p.context - p.max_tokens - prompt;
        if (room <= 0) return recover_exhausted_turn("No context left for tool results.");
        const auto share = room / static_cast<std::int64_t>(calls.size() - call_index_);
        if (share < 256) return recover_exhausted_turn("Insufficient room for this batch.");
        limit = static_cast<std::size_t>(std::min<std::int64_t>({turn_tools_.max_result_bytes,
            std::max(512, p.context / 8), share * 2}));
    }
    journal_.event("tool_call", {{"index", int(call_index_)}});
    auto display = session_.show_call(call);
    tool_started_ = Steady::now();
    execution_ = Execution{call, limit, std::move(display)};
    if (invalid_question_batch_)
        return finish_tool({Kind::Failure, "ERROR ask_user must be the only call in its batch.", true}, false);
    if (call.name == "shell" && approvals_enabled_) {
        // Only offer a decision for a complete command allowed by this turn.
        // The full action entry is shared by both screens, never the status preview.
        std::string error;
        try {
            const auto args = arguments(turn_tools_, call.name, call.arguments);
            error = shell_command_error(args.at("command").string());
        } catch (const std::exception& e) {
            error = std::string("ERROR shell ") + e.what();
        }
        if (!error.empty()) return finish_tool({Kind::Failure, std::move(error), true}, false);
        inspecting_ = false;
        execution_->approval_row = session_.transcript().size() - 1;
    }
    if (call.name == "ask_user") {
        execution_->queued = false;
        try {
            const auto args = arguments(turn_tools_, call.name, call.arguments);
            const auto& question = args.at("question").string();
            if (question.find_first_not_of(" \t\r\n") == std::string::npos || question.size() > 1024)
                throw std::runtime_error("question must contain text and fit within 1024 bytes.");
            validate_utf8(question);
            question_ = question;
        } catch (const std::exception& e) {
            return finish_tool({Kind::Failure, std::string("ERROR ask_user ") + e.what(), true}, false);
        }
        busy_ = false;
        return;
    }
    busy_ = true;
}

bool Controller::decide_shell(bool approve, const std::string& reason) {
    if (!approval_row()) return false;
    if (approve) {
        execution_->approval_row.reset();
        tool_started_ = Steady::now();
        return true;
    }
    std::string result(shell_denied);
    if (reason.find_first_not_of(" \t\r\n") != reason.npos)
        result += "\nReason: " + reason;
    if (result.size() > execution_->limit) {
        notice("Denial reason exceeds tool space. Shorten it and retry.", Kind::Error);
        return false;
    }
    finish_tool({Kind::Failure, std::move(result), true}, false);
    return true;
}

bool Controller::answer_question(const std::string& answer) {
    if (!question_) return false;
    if (connecting_zword_) {
        notice("Wait for Zword to reconnect before answering.", Kind::Error);
        return false;
    }
    if (answer.find_first_not_of(" \t\r\n") == std::string::npos) {
        notice("Enter a response, or press Esc to cancel this turn.", Kind::Error);
        return false;
    }
    try { validate_utf8(answer); }
    catch (const std::exception& e) { notice(e.what(), Kind::Error); return false; }
    const auto result = Json{{"status", "answered"}, {"answer", answer}}.dump();
    if (result.size() > static_cast<std::size_t>(turn_tools_.max_result_bytes) ||
        tokens_.current().context.tokens + message_tokens(result) + settings_.current().max_tokens >
            settings_.current().context) {
        notice("Response exceeds available tool space. Shorten it and retry.", Kind::Error);
        return false;
    }
    select_turn_tools();
    question_.reset();
    finish_tool({Kind::Success, result, true}, false);
    return true;
}

// The terminal paints the action before the worker is started.
void Controller::run_queued() {
    if (!execution_ || !execution_->queued || approval_row()) return;
    execution_->queued = false;
    worker_ = std::jthread([this](std::stop_token stop) {
        auto show = [this](Kind kind, const std::string& text) { post({kind, text}); };
        auto progress = [this, next = Steady::now(), scanning = false](SearchProgress scan) mutable {
            const auto now = Steady::now();
            if (now < next && scanning == (scan.total != 0)) return;
            scanning = scan.total != 0;
            next = now + std::chrono::milliseconds(250);
            Update update{Kind::Info, {}};
            update.search = scan;
            post(std::move(update));
        };
        Result result;
        try {
            auto& current = *execution_;
            if (current.limit && zword_ && zword_->owns(current.call.name)) {
                auto reply = zword_->call(current.call.name, current.call.arguments, stop,
                    [show](const std::string& event) { show(Kind::Output, "MCP " + event + "\n"); });
                result = {!reply.error, std::move(reply.text)};
            } else result = current.limit
                ? run_tool(current.call, turn_tools_, current.limit, stop, show, current.process,
                           catalog_, directory_ / "skills", web_, progress)
                : keeb::command(current.call.arguments, std::nullopt, 0, stop, show, current.process);
            validate_utf8(result.text);
            if (current.limit && result.text.size() > current.limit)
                result = {false, "ERROR oversized tool response. Narrow the request."};
        } catch (const std::exception& e) {
            result = {false, std::string("ERROR ") + e.what()};
        }
        post({result.success ? Kind::Success : Kind::Failure, std::move(result.text), true});
    });
}

void Controller::finish_tool(Update update, bool cancelled) {
    const bool local = execution_->limit == 0;
    const int duration = approval_row() ? 0 : elapsed_ms(tool_started_);
    const auto label = local ? "LOCAL" : execution_->call.name;
    const auto arguments = local ? std::string{} : execution_->call.arguments;
    if (!cancelled && execution_->process.background_pid()) {
        jobs_.push_back({std::move(execution_->process),
                         local ? std::filesystem::path{} : journal_.path(), tool_started_});
        job_notice(jobs_.back(), "running");
    }
    execution_.reset();
    busy_ = false;
    question_.reset();
    session_.show_result(label, update.kind, update.text);
    if (local) return;
    const bool success = update.kind == Kind::Success;
    if (label == "web_search" && success) web::remember(web_.links, update.text);
    journal_.event("tool_result", {{"index", int(call_index_)}, {"text", update.text},
        {"name", label}, {"success", success}, {"cancelled", cancelled},
        {"duration_ms", duration}});
    tokens_.tool_result(update.text);
    session_.result(call_index_++, std::move(update.text), success && !cancelled);
    if (cancelled) return abort_turn("Cancelled.");
    const auto level = loop_detector_.tool(label, arguments,
        session_.pending().rounds.back().calls[call_index_ - 1].result, success);
    if (level != LoopLevel::None) mark_loop("tool work repeated");
    if (level == LoopLevel::Persistent) tool_loop_persistent_ = true;
    next_tool();
}
}
