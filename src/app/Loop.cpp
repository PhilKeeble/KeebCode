#include "app/Controller.hpp"
#include <stdexcept>

namespace keeb {
namespace {
constexpr std::size_t max_queued_bytes = 1024 * 1024;
}

bool Controller::queue_message(const std::string& line) {
    const auto separator = queued_messages_.empty() ? 0u : 2u;
    if (separator > max_queued_bytes - queued_bytes_ ||
        line.size() > max_queued_bytes - queued_bytes_ - separator) {
        notice("Queued messages exceed 1 MiB. Draft unchanged.", Kind::Error);
        return false;
    }
    journal_.event("queued", {{"text", line}});
    queued_messages_.push_back(line);
    queued_bytes_ += line.size() + separator;
    session_.show_queued(line);
    return true;
}

void Controller::deliver_queued() {
    if (shutting_down_ || busy_ || review_ || question_ || queued_messages_.empty()) return;
    std::string combined;
    combined.reserve(queued_bytes_);
    for (const auto& message : queued_messages_) {
        if (!combined.empty()) combined += "\n\n";
        combined += message;
    }
    try {
        if (!start(combined)) return;
        queued_messages_.clear();
        queued_bytes_ = 0;
        loop_recovery_used_ = false;
    } catch (const std::exception& e) {
        notice(std::string("Queued message held. ") + e.what(), Kind::Error);
    }
}

void Controller::mark_loop(std::string_view reason) {
    if (loop_detected_) return;
    loop_detected_ = true;
    const std::string message = "Loop Detected: " + std::string(reason);
    journal_.event("loop_detected", {{"text", message}});
    session_.notice(message, Kind::Error);
}

void Controller::recover_loop() {
    if (shutting_down_) return;
    loop_detector_.reset();
    tool_loop_persistent_ = false;
    if (!queued_messages_.empty()) {
        deliver_queued();
        return;
    }
    if (loop_recovery_used_) {
        notice("Loop repeated after retry. Paused for your input.", Kind::Error);
        return;
    }
    auto tool_definitions = definitions(turn_tools_);
    tool_definitions.insert(tool_definitions.end(), turn_mcp_definitions_.begin(),
                            turn_mcp_definitions_.end());
    const auto history = session_.history();
    const auto measured = !history.turns.empty() && history.turns.back().measured_tokens > 0;
    const auto schema = !measured && !schemas_counted_ && !tool_definitions.empty()
        ? message_tokens(Json(tool_definitions).dump()) : 0;
    const auto prompt = tokens_.current().context.tokens + schema;
    if (prompt + settings_.current().max_tokens > settings_.current().context) {
        notice("Loop retry paused. Compact or send a new instruction.", Kind::Error);
        return;
    }
    loop_recovery_used_ = true;
    session_.begin_continuation();
    journal_.continuation(tokens_.current());
    notice("Retrying from completed context. Looping reasoning omitted from model request.");
    continue_turn(prompt);
}
}
