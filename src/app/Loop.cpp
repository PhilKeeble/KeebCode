#include "app/Controller.hpp"
#include <stdexcept>

namespace keeb {
void Controller::queue_message(const std::string& line) {
    queued_messages_.append(line);
    journal_.event("queued", {{"text", line}});
}

void Controller::edit_queued(std::size_t index) {
    if (index >= queued_messages_.items().size()) throw std::out_of_range("Invalid queued message");
    queue_edit_ = index;
}

void Controller::finish_queue_edit(const std::string* replacement) {
    const auto index = queue_edit_.value();
    if (replacement && *replacement != queued_messages_.items()[index]) {
        queued_messages_.replace(index, *replacement);
        journal_.event("queue_edit", {{"index", static_cast<int>(index)}, {"text", *replacement}});
    }
    queue_edit_.reset();
    // Browsing a held or resumed queue and backing out must not submit it.
    const bool deliver = delivery_deferred_ || (replacement && !replacement->empty());
    delivery_deferred_ = false;
    if (deliver) deliver_queued();
}

void Controller::deliver_queued() {
    if (shutting_down_ || busy_ || review_ || question_ || queued_messages_.empty()) return;
    if (queue_edit_) {
        delivery_deferred_ = true;
        return;
    }
    try {
        if (!start(queued_messages_.joined())) return;
        queued_messages_ = {};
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
    const auto history = session_.history();
    const auto measured = !history.turns.empty() && history.turns.back().measured_tokens > 0;
    const auto prompt = tokens_.current().context.tokens +
                        (measured || schemas_counted_ ? 0 : tool_context_tokens());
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
