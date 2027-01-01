#include "history/Journal.hpp"
#include "history/Project.hpp"
#include "data/Utf8.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace keeb {
namespace {
std::string timestamp() {
    using namespace std::chrono;
    auto now = floor<milliseconds>(system_clock::now());
    auto day = floor<days>(now);
    year_month_day calendar{day};
    hh_mm_ss time{now - day};
    char result[32];
    std::snprintf(result, sizeof result, "%04d-%02u-%02uT%02lld:%02lld:%02lld.%03lldZ",
        int(calendar.year()), unsigned(calendar.month()), unsigned(calendar.day()),
        static_cast<long long>(time.hours().count()), static_cast<long long>(time.minutes().count()),
        static_cast<long long>(time.seconds().count()),
        static_cast<long long>(time.subseconds().count()));
    return result;
}

Json delta(Totals before, Totals after, int duration) {
    return {{"sent", double(after.sent.tokens-before.sent.tokens)},
            {"received", double(after.received.tokens-before.received.tokens)}, {"duration_ms", duration}};
}
}

int elapsed_ms(Steady::time_point start) {
    return static_cast<int>(std::min<std::int64_t>(2147483647,
        std::chrono::duration_cast<std::chrono::milliseconds>(Steady::now()-start).count()));
}

Json usage_json(Totals t) {
    return {{"sent", double(t.sent.tokens)}, {"sent_estimated", t.sent.estimated},
            {"received", double(t.received.tokens)}, {"received_estimated", t.received.estimated},
            {"context", double(t.context.tokens)}, {"context_estimated", t.context.estimated}};
}

Json session_state(const Settings& settings, const char* mode, bool counted, bool zword_mcp, bool web) {
    const auto& p = settings.current();
    Json::Array tools;
    for (const auto& name : settings.tools.enabled) tools.emplace_back(name);
    return {{"enabled_tools", std::move(tools)}, {"profile", settings.selected}, {"model", p.model}, {"endpoint", p.endpoint},
            {"mode", mode}, {"thinking", p.thinking}, {"context_limit", p.context},
            {"protect_user_inputs", true},
            {"max_tokens", p.max_tokens}, {"schemas_counted", counted}, {"zword_mcp", zword_mcp},
            {"web", web}};
}

Journal::Journal(const std::filesystem::path& config) {
    directory_ = config / "history";
    prefix_ = project_history_prefix(std::filesystem::current_path().filename().string());
}

std::string Journal::take_error() { return std::exchange(error_, {}); }

void Journal::begin(const HistorySettings& settings, Json state) {
    if (active() || !settings.enabled || !pos_.path.empty()) return;
    interval_ = settings.flush_interval_ms;
    started_ = Steady::now();
    auto name = timestamp();
    std::replace(name.begin(), name.end(), ':', '-');
    try {
        std::filesystem::create_directories(directory_);
        for (int index = 0; ; ++index) {
            pos_.path = directory_ / (prefix_ + name +
                (index ? "-" + std::to_string(index) : "") + ".jsonl");
            try { file_.emplace(pos_.path, std::nullopt); break; }
            catch (const std::system_error& e) {
                if (e.code() != std::errc::file_exists || index >= 100) throw;
            }
        }
        event("session_start", {{"version", 1}, {"build", KEEBCODE_VERSION}, {"state", std::move(state)}});
    } catch (const std::exception& e) { error_ = e.what(); }
}

std::filesystem::path Journal::resume(Position position, int interval, Json state) {
    interval_ = interval;
    started_ = Steady::now();
    file_.emplace(position.path, position.size);
    std::filesystem::path backup;
    if (!position.fragment.empty()) {
        backup = file_->preserve_tail(position.path, position.size, position.fragment);
        position.fragment = {};
    } else if (position.missing_newline) {
        file_->append("\n");
        position.missing_newline = false;
    }
    pos_ = std::move(position);
    event("session_resume", {{"state", std::move(state)}, {"snapshot", true}});
    if (!active()) throw std::runtime_error(take_error());
    return backup;
}

void Journal::close(Totals totals) {
    if (active()) event("session_end", {{"model", model_}, {"totals", usage_json(totals)}});
    file_.reset();
    pos_ = {};
    options_ = {};
    options_id_ = 0;
    buffer_.clear();
}

void Journal::write(const char* type, Json fields) {
    if (!active()) return;
    try {
        if (fields.contains("state")) model_ = fields.at("state").at("model").string();
        fields["id"] = ++pos_.id;
        fields["timestamp"] = timestamp();
        fields["type"] = type;
        fields["turn"] = pos_.turn;
        fields["request"] = pos_.request;
        fields["completed"] = pos_.completed;
        fields["elapsed_ms"] = pos_.duration + elapsed_ms(started_);
        auto record = fields.dump();
        record.push_back('\n');
        file_->append(record);
    } catch (const std::exception& e) {
        error_ = e.what();
        file_.reset();
    }
}

void Journal::event(const char* type, Json fields) {
    flush(true);
    write(type, std::move(fields));
}

void Journal::stream(Kind kind, const std::string& text) {
    if (!active()) return;
    if (kind != channel_) flush(true);
    if (buffer_.empty()) flush_at_ = Steady::now() + std::chrono::milliseconds(interval_);
    channel_ = kind;
    buffer_ += text;
    if (buffer_.size() >= 65536) flush(true);
}

void Journal::flush(bool force) {
    if (buffer_.empty() || (!force && Steady::now() < flush_at_)) return;
    auto text = std::exchange(buffer_, {});
    if (channel_ == Kind::Output) {
        // A shell pipe can split a UTF-8 sequence or carry arbitrary binary bytes.
        try { validate_utf8(text); }
        catch (const std::exception&) {
            Json::Array bytes;
            for (unsigned char c : text) bytes.emplace_back(int(c));
            write("output", {{"bytes", std::move(bytes)}});
            return;
        }
    }
    write(channel_ == Kind::Thinking ? "thinking" : channel_ == Kind::Output ? "output" : "answer",
          {{"text", std::move(text)}});
}

void Journal::user(const std::string& text, Totals totals) {
    if (!active()) return;
    ++pos_.turn;
    turn_start_ = Steady::now();
    before_turn_ = totals;
    event("user", {{"text", text}});
}

void Journal::continuation(Totals totals) {
    if (!active()) return;
    ++pos_.turn;
    turn_start_ = Steady::now();
    before_turn_ = totals;
    event("continuation");
}

void Journal::end_turn(bool committed, std::int64_t measured, Totals totals) {
    if (!active()) return;
    if (committed) ++pos_.completed;
    auto data = delta(before_turn_, totals, elapsed_ms(turn_start_));
    data["model"] = model_;
    data["totals"] = usage_json(totals);
    data["committed"] = committed;
    if (!committed) data["retained"] = true;
    data["measured_tokens"] = double(measured);
    event("turn_end", std::move(data));
}

void Journal::request(const Json& options, const std::string& endpoint, const char* purpose,
                      const std::string& user, int prefix, int keep_rounds, Totals totals,
                      const std::string& catalog) {
    if (!active()) return;
    ++pos_.request;
    before_request_ = totals;
    if (options != options_) {
        options_ = options;
        event("options", {{"body", options_}});
        options_id_ = pos_.id;
    }
    Json fields{{"options_id", options_id_}, {"through_id", pos_.id},
                {"purpose", purpose}, {"url", endpoint + "/chat/completions"},
                {"reasoning_replay", true}};
    if (prefix) {
        fields["prefix"] = prefix;
        fields["prompt"] = user;
        if (keep_rounds) fields["keep_rounds"] = keep_rounds;
    }
    if (!catalog.empty()) fields["catalog"] = catalog;
    event("request", std::move(fields));
}

void Journal::finish_request(Totals totals, Usage usage, const std::string& reason,
                             int first, int answer, int ms) {
    if (!active()) return;
    auto data = delta(before_request_, totals, ms);
    data["finish_reason"] = usage.finish_reason.empty() ? reason : usage.finish_reason;
    data["outcome"] = reason;
    data["first_token_ms"] = first;
    data["first_answer_ms"] = answer;
    data["sent_estimated"] = usage.prompt < 0;
    data["received_estimated"] = usage.completion < 0;
    if (usage.reasoning >= 0) data["reasoning_tokens"] = usage.reasoning;
    if (ms) data["tokens_per_second"] = data.at("received").number() * 1000 / ms;
    data["totals"] = usage_json(totals);
    event("request_end", std::move(data));
}
}
