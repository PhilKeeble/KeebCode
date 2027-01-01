#pragma once

#include "config/Settings.hpp"
#include "data/Json.hpp"
#include "core/Tokens.hpp"
#include "host/Http.hpp"
#include <functional>
#include <stdexcept>
#include <stop_token>
#include <string_view>

namespace keeb {
struct GenerationLimit : std::runtime_error {
    GenerationLimit() : std::runtime_error("Generation ended with length") {}
};

using Output = std::function<void(Kind, const std::string&)>;
struct ToolFragment {
    std::size_t index;
    std::string name, arguments;
};
using ToolProgress = std::function<void(ToolFragment)>;

Json request_options(const Profile& profile, const ToolSettings* tools);
http::Request model_request(const Profile& profile, std::string method, std::string_view path,
                            std::string_view body = {});
std::string request_body(Json options, History history, const std::string& user, const Turn* pending,
                         bool replay_reasoning = true, std::string_view catalog = {});
std::string request_body(const Profile& profile, History history, const std::string& user,
                         const ToolSettings* tools = nullptr, const Turn* pending = nullptr);
std::vector<Call> stream_chat(const Profile& profile, const std::string& body, std::stop_token stop,
                              const Output& output, Usage& usage, const ToolProgress& progress = {});

class Decoder {
public:
    explicit Decoder(const Output& output, const ToolProgress& progress = {}) : output_(output), progress_(progress) {}
    void accept(std::string_view data);
    std::vector<Call> finish();
    Usage usage() const { return usage_; }
private:
    enum class Channel { Prefix, Thinking, Answer };
    void content(const std::string& part);
    void emit(Kind kind, const std::string& part);
    Channel channel_ = Channel::Prefix;
    std::string pending_;
    Output output_;
    ToolProgress progress_;
    Usage usage_;
    bool done_ = false, finished_ = false, answered_ = false, saw_reasoning_ = false;
    std::vector<Call> calls_;
};
}
