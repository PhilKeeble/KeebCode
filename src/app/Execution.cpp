#include "app/Controller.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
void Controller::local_command(const std::string& line) {
    session_.notice("LOCAL  !" + line, Kind::Action);
    tool_started_ = Steady::now();
    execution_ = Execution{{{}, "shell", line, {}}, 0, {line.substr(0, 256)}};
    busy_ = true;
}

void Controller::abort_turn(const std::string& reason) {
    steering_tokens_ = 0;
    tokens_.abort_tools();
    execution_.reset();
    busy_ = false;
    const auto retained = turn_meter_.interrupted_size(session_.pending());
    session_.finish(false, retained);
    schemas_counted_ = false;
    summary_attempted_ = false;
    tokens_.recount(session_.history());
    journal_.end_turn(false, retained, tokens_.current());
    notice(reason + " Context retained. File changes remain.", Kind::Failure);
}

void Controller::begin_tools(std::vector<Call> calls) {
    const auto& options = turn_tools_;
    if (options.enabled.empty() && turn_mcp_definitions_.empty())
        return abort_turn("Tools disabled. Nothing executed.");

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
        if (compaction_due(prompt, settings_.compaction, p) &&
            checkpoint_for_compaction("Context threshold reached during tool work.")) return;
        return continue_turn(prompt);
    }
    const auto room = p.context - p.max_tokens - prompt - steering_tokens_;
    if (room <= 0) return recover_exhausted_turn("No context left for tool results.");

    // Split remaining space across this batch, leaving room for protocol framing.
    const auto share = room / static_cast<std::int64_t>(calls.size() - call_index_);
    if (share < 256) return recover_exhausted_turn("Insufficient room for this batch.");
    const auto limit = std::min<std::int64_t>({turn_tools_.max_result_bytes,
        std::max(512, p.context / 8), share * 2});
    auto& call = calls[call_index_];
    journal_.event("tool_call", {{"index", int(call_index_)}});
    auto display = session_.show_call(call);
    tool_started_ = Steady::now();
    execution_ = Execution{call, static_cast<std::size_t>(limit), std::move(display)};
    busy_ = true;
}

// The terminal paints the action before the worker is started.
void Controller::run_queued() {
    if (!execution_ || !execution_->queued) return;
    execution_->queued = false;
    worker_ = std::jthread([this](std::stop_token stop) {
        auto show = [this](Kind kind, const std::string& text) { post({kind, text}); };
        Result result;
        try {
            auto& current = *execution_;
            if (current.limit && zword_ && zword_->owns(current.call.name)) {
                auto reply = zword_->call(current.call.name, current.call.arguments, stop,
                    [show](const std::string& event) { show(Kind::Output, "MCP " + event + "\n"); });
                result = {!reply.error, std::move(reply.text)};
            } else result = current.limit
                ? run_tool(current.call, turn_tools_, current.limit, stop, show, current.process)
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
    const auto label = local ? "LOCAL" : execution_->call.name;
    if (!cancelled && execution_->process.background_pid()) {
        jobs_.push_back({std::move(execution_->process),
                         local ? std::filesystem::path{} : journal_.path(), tool_started_});
        job_notice(jobs_.back(), "running");
    }
    execution_.reset();
    busy_ = false;
    session_.show_result(label, update.kind, update.text);
    if (local) return;
    const bool success = update.kind == Kind::Success;
    journal_.event("tool_result", {{"index", int(call_index_)}, {"text", update.text},
        {"name", label}, {"success", success}, {"cancelled", cancelled},
        {"duration_ms", elapsed_ms(tool_started_)}});
    tokens_.tool_result(update.text);
    session_.result(call_index_++, std::move(update.text));
    if (cancelled) return abort_turn("Cancelled.");
    next_tool();
}
}
