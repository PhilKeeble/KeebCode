#pragma once
#include "config/Settings.hpp"
#include "core/Tokens.hpp"
#include "data/Json.hpp"
#include "host/LogFile.hpp"
#include <chrono>

namespace keeb {
using Steady = std::chrono::steady_clock;
int elapsed_ms(Steady::time_point start);
Json usage_json(Totals totals);
Json session_state(const Settings& settings, const char* mode, bool schemas_counted,
                   bool zword_mcp, bool web);

struct Position {
    std::filesystem::path path;
    std::uintmax_t size = 0;
    int id = 0, turn = 0, request = 0, completed = 0;
    double duration = 0;
    bool missing_newline = false;
    std::string fragment;
};

class Journal {
public:
    explicit Journal(const std::filesystem::path& config);
    const auto& directory() const { return directory_; }
    const auto& prefix() const { return prefix_; }
    const auto& path() const { return pos_.path; }
    void set_interval(int ms) { interval_ = ms; }
    bool active() const { return file_.has_value(); }
    std::string take_error();
    void begin(const HistorySettings& settings, Json state);
    std::filesystem::path resume(Position position, int interval, Json state);
    void close(Totals totals);
    void event(const char* type, Json fields = Json::Object{});
    void stream(Kind kind, const std::string& text);
    void flush(bool force = false);
    void user(const std::string& text, Totals totals);
    void continuation(Totals totals);
    void end_turn(bool committed, std::int64_t measured, Totals totals);
    void request(const Json& options, const std::string& endpoint, const char* purpose,
                 const std::string& user, int prefix, int keep_rounds, Totals totals,
                 const std::string& catalog = {});
    void finish_request(Totals totals, Usage usage, const std::string& reason, int first, int answer, int ms);
private:
    void write(const char* type, Json fields);
    std::filesystem::path directory_;
    std::string prefix_;
    std::optional<LogFile> file_;
    Position pos_;
    std::string error_, buffer_, model_;
    Kind channel_ = Kind::Answer;
    Steady::time_point started_, turn_start_, flush_at_;
    int interval_ = 1000;
    Totals before_request_, before_turn_;
    Json options_;
    int options_id_ = 0;
};
}
