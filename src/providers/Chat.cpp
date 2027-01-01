#include "providers/Chat.hpp"
#include "host/Http.hpp"
#include "net/Sse.hpp"
#include "data/Json.hpp"
#include "tools/Registry.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {

namespace {
void append_round(Json::Array& messages, const Round& round, bool replay_reasoning) {
    Json::Array calls;
    for (const auto& call : round.calls) {
        Json function{{"name", call.name}, {"arguments", call.arguments}};
        calls.push_back({{"id", call.id}, {"type", "function"}, {"function", std::move(function)}});
    }
    Json assistant{{"role", "assistant"}, {"content", round.text}, {"tool_calls", std::move(calls)}};
    if (replay_reasoning && !round.reasoning.empty())
        assistant["reasoning_content"] = round.reasoning;
    messages.push_back(std::move(assistant));
    for (const auto& call : round.calls)
        messages.emplace_back(Json::Object{{"role", "tool"}, {"tool_call_id", call.id}, {"content", call.result}});
}

void append_rounds(Json::Array& messages, const Turn& turn, bool replay_reasoning) {
    auto steer = turn.steering.begin();
    for (std::size_t i = 0; ; ++i) {
        while (steer != turn.steering.end() && steer->after_rounds == i) {
            messages.emplace_back(Json::Object{{"role", "user"}, {"content", steer->text}});
            ++steer;
        }
        if (i == turn.rounds.size()) break;
        append_round(messages, turn.rounds[i], replay_reasoning);
    }
}
}

std::string request_body(const Profile& p, History history, const std::string& user,
                         const ToolSettings* tools, const Turn* pending) {
    return request_body(request_options(p, tools), history, user, pending);
}

std::string request_body(Json request, History history, const std::string& user, const Turn* pending,
                         bool replay_reasoning, std::string_view catalog) {
    Json::Array messages;
    for (const auto& file : history.instructions)
        messages.push_back({{"role", "system"}, {"content", file.text}});
    for (const auto& skill : history.skills)
        messages.push_back({{"role", "system"}, {"content", skill.text}});
    if (!catalog.empty())
        messages.push_back({{"role", "system"}, {"content", std::string(catalog)}});
    for (const auto& turn : history.turns) {
        if (!turn.user.empty()) messages.push_back({{"role", "user"}, {"content", turn.user}});
        if (&turn == &history.turns.front()) {
            for (const auto& input : history.inputs) {
                if (const auto* text = std::get_if<std::string>(&input))
                    messages.emplace_back(Json::Object{{"role", "user"}, {"content", *text}});
                else append_round(messages, std::get<Round>(input), replay_reasoning);
            }
        }
        if (&turn == &history.turns.front() && history.summarized && !turn.answer.empty())
            messages.push_back({{"role", "assistant"}, {"content", turn.answer}});
        append_rounds(messages, turn, replay_reasoning);
        if (!turn.answer.empty() && (&turn != &history.turns.front() || !history.summarized)) {
            Json assistant{{"role", "assistant"}, {"content", turn.answer}};
            if (replay_reasoning && !turn.reasoning.empty())
                assistant["reasoning_content"] = turn.reasoning;
            messages.push_back(std::move(assistant));
        } else if (turn.answer.empty() && replay_reasoning && !turn.reasoning.empty()) {
            messages.push_back({{"role", "assistant"}, {"content", ""},
                                {"reasoning_content", turn.reasoning}});
        }
    }
    if (!user.empty()) messages.push_back({{"role", "user"}, {"content", user}});
    if (pending) append_rounds(messages, *pending, replay_reasoning);
    request["messages"] = std::move(messages);
    return request.dump();
}

Json request_options(const Profile& p, const ToolSettings* tools) {
    Json request{{"model", p.model}, {"stream", true}};
    if (tools && !tools->enabled.empty()) request["tools"] = definitions(*tools);
    if (p.max_tokens) request["max_tokens"] = p.max_tokens;
    if (p.stream_usage) request["stream_options"] = {{"include_usage", true}};
    if (p.preserve_thinking) request["preserve_thinking"] = true;
    for (const auto& [key, value] : p.sampling) request[key] = value;
    if (p.sampling.contains("top_k")) request["top_k"] = static_cast<int>(p.sampling.at("top_k"));
    if (!p.thinking.empty()) {
        if (p.thinking_format == "chat_template_kwargs")
            request["chat_template_kwargs"] = {{"reasoning_effort", p.thinking}};
        else request["reasoning_effort"] = p.thinking;
    }
    return request;
}

http::Request model_request(const Profile& profile, std::string method, std::string_view path,
                            std::string_view body) {
    http::Request request{std::move(method), profile.endpoint + std::string(path), body, {}};
    if (!profile.api_key.empty()) request.headers.emplace_back("Authorization", "Bearer " + profile.api_key);
    if (request.method == "POST") request.headers.emplace_back("Content-Type", "application/json");
    return request;
}

void Decoder::emit(Kind kind, const std::string& part) {
    if (part.empty()) return;
    output_(kind, part);
    if (kind == Kind::Answer) answered_ = true;
    if (kind == Kind::Thinking) saw_reasoning_ = true;
}

// Support servers that stream a leading <think> block in the content field.
void Decoder::content(const std::string& part) {
    constexpr std::string_view open = "<think>";
    constexpr std::string_view close = "</think>";
    if (channel_ == Channel::Answer) return emit(Kind::Answer, part);
    pending_ += part;
    if (channel_ == Channel::Prefix) {
        if (pending_.size() < open.size() && open.starts_with(pending_)) return;
        if (!pending_.starts_with(open)) {
            channel_ = Channel::Answer;
            emit(Kind::Answer, pending_);
            pending_.clear();
            return;
        }
        pending_.erase(0, open.size());
        channel_ = Channel::Thinking;
    }
    auto end = pending_.find(close);
    if (end == std::string::npos) {
        // Hold only a suffix that might be part of the closing delimiter.
        auto tail = std::min(pending_.size(), close.size() - 1);
        while (tail && !close.starts_with(std::string_view(pending_).substr(pending_.size() - tail))) --tail;
        emit(Kind::Thinking, pending_.substr(0, pending_.size() - tail));
        pending_.erase(0, pending_.size() - tail);
        return;
    }
    emit(Kind::Thinking, pending_.substr(0, end));
    channel_ = Channel::Answer;
    emit(Kind::Answer, pending_.substr(end + close.size()));
    pending_.clear();
}

void Decoder::accept(std::string_view data) {
    if (done_ || data.empty()) return;
    if (data == "[DONE]") {
        done_ = true;
        return;
    }
    const auto event = Json::parse(data);
    if (event.contains("error")) throw std::runtime_error(event.at("error").dump());
    if (event.contains("usage") && event.at("usage").is_object()) {
        const auto& usage = event.at("usage");
        if (usage.contains("prompt_tokens")) usage_.prompt = usage.at("prompt_tokens").integer();
        if (usage.contains("completion_tokens")) usage_.completion = usage.at("completion_tokens").integer();
        if (usage.contains("completion_tokens_details")) {
            const auto& details = usage.at("completion_tokens_details");
            if (details.contains("reasoning_tokens"))
                usage_.reasoning = details.at("reasoning_tokens").integer();
        }
    }
    if (!event.contains("choices") || event.at("choices").array().empty()) return;
    const auto& choice = event.at("choices").array().at(0);
    if (choice.contains("finish_reason") && !choice.at("finish_reason").is_null()) {
        usage_.finish_reason = choice.at("finish_reason").string();
        finished_ = true;
    }
    if (!choice.contains("delta")) return;
    const auto& delta = choice.at("delta");
    if (delta.contains("tool_calls") && !delta.at("tool_calls").is_null()) {
        for (const auto& part : delta.at("tool_calls").array()) {
            const int index = part.contains("index") ? part.at("index").integer() : 0;
            if (index < 0 || index >= 32) throw std::runtime_error("Invalid tool call index");
            const auto slot = static_cast<std::size_t>(index);
            if (slot >= calls_.size()) calls_.resize(slot + 1);
            auto& call = calls_[slot];
            if (part.contains("id") && !part.at("id").is_null()) {
                const auto& id = part.at("id").string();
                if (!id.empty() && id != call.id) {
                    if (!call.id.empty()) throw std::runtime_error("Conflicting tool call IDs");
                    call.id = id;
                }
            }
            ToolFragment fragment{slot, {}, {}};
            if (part.contains("function")) {
                const auto& fn = part.at("function");
                if (fn.contains("name") && !fn.at("name").is_null()) fragment.name = fn.at("name").string();
                if (fn.contains("arguments") && !fn.at("arguments").is_null())
                    fragment.arguments = fn.at("arguments").string();
            }
            call.name += fragment.name;
            call.arguments += fragment.arguments;
            if (call.name.size() > 128 || call.id.size() > 256 || call.arguments.size() > 4 * 1024 * 1024)
                throw std::runtime_error("Tool call exceeds size limit");
            if (progress_) progress_(std::move(fragment));
        }
    }
    auto field = [&](const char* key) -> std::string {
        if (!delta.contains(key) || !delta.at(key).is_string()) return {};
        return delta.at(key).string();
    };
    auto reasoning = field("reasoning_content");
    emit(Kind::Thinking, reasoning.empty() ? field("reasoning") : reasoning);
    content(field("content"));
}

std::vector<Call> Decoder::finish() {
    emit(channel_ == Channel::Thinking ? Kind::Thinking : Kind::Answer, pending_);
    pending_.clear();
    if (!finished_ && !done_) throw std::runtime_error("Stream ended before completion");
    if (usage_.finish_reason == "length") throw GenerationLimit{};
    if (usage_.finish_reason == "tool_calls" || !calls_.empty()) {
        if (calls_.empty() || (usage_.finish_reason != "tool_calls" && usage_.finish_reason != "stop"))
            throw std::runtime_error("Incomplete tool call stream");
        for (const auto& call : calls_)
            if (call.id.empty() || call.name.empty() || std::ranges::count(calls_, call.id, &Call::id) != 1)
                throw std::runtime_error("Missing or duplicate tool call identity");
        return std::move(calls_);
    }
    if (finished_ && usage_.finish_reason != "stop") throw std::runtime_error("Generation ended with " + usage_.finish_reason);
    if (!answered_) throw std::runtime_error(saw_reasoning_
        ? "Server stopped after reasoning without an answer or tool call."
        : "Server stopped without an answer or tool call.");
    return {};
}

std::vector<Call> stream_chat(const Profile& profile, const std::string& body, std::stop_token stop,
                              const Output& output, Usage& usage, const ToolProgress& progress) {
    Decoder decoder(output, progress);
    Sse sse([&](std::string_view event) {
        decoder.accept(event);
        usage = decoder.usage();
    });
    http::perform(model_request(profile, "POST", "/chat/completions", body), stop,
                  [&](const http::Response&, std::string_view bytes) { sse.feed(bytes); });
    sse.finish();
    return decoder.finish();
}
}
