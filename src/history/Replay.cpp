#include "history/Replay.hpp"
#include "core/Compaction.hpp"
#include "providers/Chat.hpp"
#include <algorithm>
#include <fstream>
#include <cmath>

namespace keeb {
namespace {
std::int64_t count(const Json& value) {
    double n = value.number();
    if (n < 0 || n > 9007199254740991.0 || n != std::trunc(n))
        throw std::runtime_error("Invalid history counter");
    return static_cast<std::int64_t>(n);
}

Totals totals(const Json& data) {
    auto part = [&](const std::string& field) {
        return Count{count(data.at(field)), data.at(field+"_estimated").boolean()};
    };
    return {part("sent"), part("received"), part("context")};
}

std::string output(const Json& event) {
    if (event.contains("text")) return event.at("text").string();
    std::string result;
    for (const auto& byte : event.at("bytes").array()) result += static_cast<char>(byte.integer());
    return result;
}

std::string body(History history, const Turn& turn, const Json& event, const Json& options) {
    const bool reasoning = event.contains("reasoning_replay") && event.at("reasoning_replay").boolean();
    if (event.at("purpose").string() == "summary") {
        auto prefix = count(event.at("prefix"));
        if (std::size_t(prefix) > history.turns.size()) throw std::runtime_error("Invalid summary request");
        const auto keep_rounds = event.contains("keep_rounds") ? count(event.at("keep_rounds")) : 0;
        auto older = summary_turns(history, prefix, keep_rounds);
        history.turns = older;
        return request_body(options, history, event.at("prompt").string(), nullptr, reasoning);
    }
    const auto catalog = event.contains("catalog") ? event.at("catalog").string() : std::string{};
    return request_body(options, history, turn.user, &turn, reasoning, catalog);
}

struct Reader {
    Replay result;
    std::string summary;
    Json options;
    int options_id = 0;
    bool summarizing = false;
    bool reply_complete = false;
    std::optional<std::string> pending_question;
    std::optional<Count> pending_context;
    TurnMeter meter;

    // F2 reconstructs what went over the wire. Earlier recordings kept only
    // explicit corrections and left a split turn's user text after the summary.
    std::vector<PreservedInput> recorded_corrections;
    std::string split_user;

    std::string inspect(const Json& event) const {
        auto history = result.session.history();
        std::vector<Turn> turns;
        if (history.summarized && !result.state.contains("protect_user_inputs")) {
            history.inputs = recorded_corrections;
            if (!split_user.empty() && history.turns.size() > 1) {
                turns.assign(history.turns.begin(), history.turns.end());
                turns[1].user = split_user;
                history.turns = turns;
            }
        }
        return body(history, result.session.pending(), event, options);
    }

    // Older sessions may have sent more requests after dropping a cancelled
    // turn. Keep F2 faithful to those requests until the first snapshot resume.
    struct Deferred {
        std::size_t index;
        Turn turn;
    };
    std::vector<Deferred> deferred;

    void defer_interruption() {
        auto& session = result.session;
        if (!session.pending_active()) return;
        auto turn = session.take_interrupted();
        turn.measured_tokens = meter.interrupted_size(turn);
        deferred.push_back({session.history().turns.size(), std::move(turn)});
    }

    void snapshot() {
        auto& session = result.session;
        if (pending_question && session.pending_active()) {
            for (auto it = deferred.rbegin(); it != deferred.rend(); ++it)
                session.restore_turn(it->index, std::move(it->turn));
            deferred.clear();
            result.question = pending_question;
            if (pending_context) {
                auto restored = result.tokens.current();
                restored.context = *pending_context;
                result.tokens.restore(restored);
            }
            return;
        }
        if (deferred.empty() && !session.pending_active()) return;
        session.finish(reply_complete, reply_complete ? 0 : meter.interrupted_size(session.pending()));
        for (auto it = deferred.rbegin(); it != deferred.rend(); ++it)
            session.restore_turn(it->index, std::move(it->turn));
        deferred.clear();
        result.tokens.recount(session.history());
        result.counted = false;
        result.summary_attempted = false;
    }

    bool read(const Json& e, int target) {
        const auto& type = e.at("type").string();
        auto& pos = result.position;
        auto& session = result.session;
        auto text = [&]() -> const std::string& { return e.at("text").string(); };
        if (e.at("id").integer() != ++pos.id || (pos.id == 1 && type != "session_start"))
            throw std::runtime_error("Missing history events");
        pos.turn = e.at("turn").integer();
        pos.completed = e.at("completed").integer();
        pos.request = e.at("request").integer();
        pos.duration = double(count(e.at("elapsed_ms")));
        if (type == "session_start" || type == "session_resume" || type == "state") {
            if (type == "session_start" && (pos.id != 1 || e.at("version").integer() != 1))
                throw std::runtime_error("Unknown history version");
            if (type == "session_resume") {
                if (e.contains("snapshot") && e.at("snapshot").boolean()) snapshot();
                else defer_interruption();
                reply_complete = false;
                summarizing = false;
                summary.clear();
            }
            if (e.contains("reset") && e.at("reset").boolean()) session.reset_measurements();
            result.state = e.at("state");
            if (type == "session_start") {
                auto saved = [&](const char* field) {
                    return result.state.contains(field) ? result.state.at(field).string() : std::string{};
                };
                session = Session(saved("system_md"), saved("agents_md"));
                result.tokens.recount(session.history());
            }
            result.state.at("model").string();
            if (e.contains("summary_attempted")) result.summary_attempted = e.at("summary_attempted").boolean();
            result.counted = result.state.at("schemas_counted").boolean();
            if (e.contains("totals")) result.tokens.restore(totals(e.at("totals")));
        } else if (type == "skill") {
            session.activate({e.at("name").string(), text()});
            result.tokens.recount(session.history());
        } else if (type == "user") {
            session.begin(text(), !result.queued.empty());
            result.queued = {};
            pending_question.reset();
            reply_complete = false;
            meter = {};
        } else if (type == "continuation") {
            reply_complete = false;
            meter = {};
            session.begin_continuation();
        } else if (type == "steer") session.steer(text());
        else if (type == "queued") result.queued.append(text());
        else if (type == "queue_edit") result.queued.replace(e.at("index").integer(), text());
        else if (type == "loop_detected") {
            result.loop_detected = true;
            session.notice(text(), Kind::Error);
        } else if (type == "loop_omitted") session.omit_looped_generation();
        else if (type == "info") session.notice(text());
        else if (type == "error") session.notice(text(), Kind::Error);
        else if (type == "failure") session.notice(text(), Kind::Failure);
        else if (type == "mark") session.notice(text(), Kind::Mark);
        else if (type == "diff") session.notice(text(), Kind::Diff);
        else if (type == "thinking") session.append(Kind::Thinking, text());
        else if (type == "output") session.append(Kind::Output, output(e));
        else if (type == "answer") {
            if (summarizing) summary += text();
            session.append(Kind::Answer, text());
        } else if (type == "options") {
            options = e.at("body");
            options_id = pos.id;
        } else if (type == "request") {
            reply_complete = false;
            if (e.at("through_id").integer() != pos.id-1 || e.at("options_id").integer() != options_id)
                throw std::runtime_error("Missing request options");
            if (pos.request != int(result.details.size())+1) throw std::runtime_error("Invalid request sequence");
            const auto& purpose = e.at("purpose").string();
            if (purpose == "steer") session.discard_partial_answer();
            result.details.push_back("Turn " + std::to_string(pos.turn) + "  " + purpose);
            summarizing = purpose == "summary";
            if (!summarizing) {
                meter.request(session.pending());
                result.last_catalog = e.contains("catalog") ? e.at("catalog").string() : std::string{};
            }
            if (summarizing) {
                result.summary_attempted = true;
                summary.clear();
            }
            if (target && target == pos.request) {
                result.request = inspect(e);
                return true;
            }
        } else if (type == "request_end" || type == "session_end") {
            auto usage = totals(e.at("totals"));
            if (type == "request_end") {
                if (e.at("outcome").string() == "tool_calls") pending_context = usage.context;
                if (result.details.empty()) throw std::runtime_error("Missing request");
                result.details.back() += "  " + e.at("finish_reason").string() + "  " +
                    (e.at("sent_estimated").boolean() ? "~" : "") + std::to_string(count(e.at("sent"))) +
                    " in  " + (e.at("received_estimated").boolean() ? "~" : "") +
                    std::to_string(count(e.at("received"))) + " out  " +
                    std::to_string(count(e.at("duration_ms"))) + " ms";
                reply_complete = !summarizing && e.at("outcome").string() == "stop";
                if (!summarizing && !e.at("sent_estimated").boolean())
                    meter.measured(count(e.at("sent")), result.tokens.committed_context());
                usage.context = result.tokens.current().context;
            }
            result.tokens.restore(usage);
        } else if (type == "turn_end") {
            pending_question.reset();
            result.question.reset();
            bool committed = e.at("committed").boolean();
            const bool retained = e.contains("retained") && e.at("retained").boolean();
            if (committed || retained) session.finish(committed, count(e.at("measured_tokens")));
            else defer_interruption();
            reply_complete = false;
            result.tokens.restore(totals(e.at("totals")));
            if (committed || retained) {
                result.counted = committed;
                result.summary_attempted = false;
            }
        } else if (type == "tool_batch") {
            std::vector<Call> calls;
            for (const auto& c : e.at("calls").array())
                calls.push_back({c.at("id").string(), c.at("name").string(), c.at("arguments").string(), {}});
            session.begin_round(std::move(calls));
        } else if (type == "tool_call" || type == "tool_result") {
            auto index = count(e.at("index"));
            if (session.pending().rounds.empty()) throw std::runtime_error("Missing tool batch");
            const auto& call = session.pending().rounds.back().calls.at(index);
            if (type == "tool_call") {
                session.show_call(call);
                if (call.name == "ask_user" && session.pending().rounds.back().calls.size() == 1)
                    pending_question = Json::parse(call.arguments).at("question").string();
            }
            else {
                if (call.name == "ask_user") {
                    pending_question.reset();
                    pending_context.reset();
                    result.question.reset();
                }
                session.show_result(call.name, e.at("success").boolean() ? Kind::Success : Kind::Failure, text());
                if (call.name == "web_search" && e.at("success").boolean())
                    web::remember(result.web_links, text());
                session.result(index, text(), e.at("success").boolean() &&
                    !(e.contains("cancelled") && e.at("cancelled").boolean()));
            }
        } else if (type == "pin") {
            if (target) recorded_corrections.emplace_back(text());
            session.restore_input(text());
            session.notice("Pinned after the original task\n" + text());
            result.tokens.recount(session.history());
            result.summary_attempted = false;
        } else if (type == "accept") {
            const auto prefix = static_cast<std::size_t>(count(e.at("prefix")));
            const auto keep_rounds = e.contains("keep_rounds")
                ? static_cast<std::size_t>(count(e.at("keep_rounds"))) : 0;
            const auto turns = session.history().turns;
            if (target && prefix > 1 && prefix <= turns.size() &&
                !result.state.contains("protect_user_inputs")) {
                const auto& boundary = turns[prefix - 1];
                if (!keep_rounds || prefix != 2 || !boundary.user.empty()) split_user = {};
                if (keep_rounds && keep_rounds < boundary.rounds.size() &&
                    !boundary.user.empty()) split_user = boundary.user;
            }
            session.replace_prefix(prefix, keep_rounds, std::move(summary));
            // Older summaries never saw the omitted exchanges. Restore those
            // after the accepted summary, preserving its original task.
            for (auto& item : deferred)
                item.index = item.index > prefix ? item.index - prefix + 1 : 1;
            result.tokens.restore(totals(e.at("totals")));
            result.counted = false;
            summarizing = false;
        } else if (type == "discard" || type == "summary_failed") {
            summarizing = false;
            summary.clear();
        } else if (type != "preview") throw std::runtime_error("Unknown history event");
        return false;
    }
};

std::ifstream open_log(const std::filesystem::path& path) {
    if (!std::filesystem::is_regular_file(std::filesystem::symlink_status(path)))
        throw std::runtime_error("Expected a regular history file");
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot read history file");
    return input;
}

// Index the header and tail only. Older transcripts can be many megabytes.
std::string label(const std::filesystem::path& path) {
    auto input = open_log(path);
    std::string line, title;
    std::getline(input, line);
    auto start = Json::parse(line);
    auto date = start.at("timestamp").string().substr(0,19);
    std::replace(date.begin(), date.end(), 'T', ' ');
    for (int i = 0; i < 16 && std::getline(input, line); ++i) {
        if (input.eof()) break;
        auto event = Json::parse(line);
        if (event.at("type").string() == "user") { title = event.at("text").string().substr(0,200); break; }
        if (event.at("type").string() == "mark" && title.empty()) title = event.at("text").string().substr(0,200);
    }
    input.clear();
    input.seekg(0, std::ios::end);
    auto size = input.tellg();
    auto tail = std::min<std::streamoff>(size, 4096);
    input.seekg(-tail, std::ios::end);
    std::string last;
    while (std::getline(input, line)) last = input.eof() ? std::string{} : line;
    auto model = start.at("state").at("model").string();
    std::string stats = "open/interrupted";
    if (last.starts_with('{')) {
        auto end = Json::parse(last);
        if (end.contains("model")) model = end.at("model").string();
        if (end.contains("totals")) {
            auto usage = totals(end.at("totals"));
            stats = std::to_string(end.at("completed").integer()) + " completed  " +
                    std::to_string(usage.sent.tokens) + "/" + std::to_string(usage.received.tokens) +
                    " tok  " + std::to_string(count(end.at("elapsed_ms"))/1000) + "s";
        }
    }
    return date + "  " + model + "  " + stats + "  " + title;
}
}

std::vector<Listing> list_history(const std::filesystem::path& directory, std::string_view prefix) {
    std::vector<Listing> items;
    if (!std::filesystem::exists(directory)) return items;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        const auto& path = entry.path();
        if (!path.filename().string().starts_with(prefix) || path.extension() != ".jsonl" ||
            !std::filesystem::is_regular_file(entry.symlink_status())) continue;
        try { items.push_back({path, label(path)}); }
        catch (const std::exception&) { items.push_back({path, path.filename().string() + "  unreadable"}); }
    }
    std::ranges::sort(items, std::greater{}, &Listing::path);
    return items;
}

Replay replay(const std::filesystem::path& path, int request) {
    Reader reader;
    auto& result = reader.result;
    result.position.path = path;
    result.position.size = std::filesystem::file_size(path);
    auto input = open_log(path);
    std::string line;
    while (std::getline(input, line)) {
        Json event;
        try { event = Json::parse(line); }
        catch (const std::runtime_error&) {
            if (!input.eof() || input.bad() || !result.position.id) throw;
            result.position.fragment = std::move(line);
            result.session.notice("Incomplete final record. Resume will save the fragment as .partial.", Kind::Error);
            break;
        }
        if (input.eof()) result.position.missing_newline = true;
        if (reader.read(event, request)) return std::move(result);
    }
    // A new options event can be the last complete write before a crash.
    if (reader.options_id == result.position.id) result.position.request = int(result.details.size());
    if (result.position.request != int(result.details.size())) throw std::runtime_error("Incomplete request index");
    if (!input.eof() || input.bad() || !result.position.id || request) throw std::runtime_error("Incomplete history");
    reader.snapshot();
    return std::move(result);
}
}
