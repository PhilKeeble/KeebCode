#include "app/Probe.hpp"
#include "data/Json.hpp"
#include "host/Http.hpp"
#include "providers/Chat.hpp"
#include <algorithm>
#include <iostream>
#include <stdexcept>

namespace keeb {
void probe(const Profile& profile, bool generate) {
    std::string model_list;
    http::perform(model_request(profile, "GET", "/models"), {},
                  [&](const http::Response&, std::string_view bytes) { model_list += bytes; });
    const auto models = Json::parse(model_list);
    bool match = false;
    for (const auto& item : models.at("data").array()) {
        auto id = item.at("id").string();
        std::cout << "Model " << Json(id).dump() << '\n';
        match |= id == profile.model;
    }
    if (!match) throw std::runtime_error("Check model alias in models.toml");
    if (!generate) return;

    auto p = profile;
    p.max_tokens = p.max_tokens ? std::min(512, p.max_tokens) : std::min(512, p.context - 1);
    auto request = request_body(p, {}, "Reply with OK.");
    std::cout << "POST /chat/completions " << request << std::endl;
    Usage usage;
    stream_chat(p, request, {}, [](Kind kind, const std::string& text) {
        std::cout << (kind == Kind::Thinking ? "Thinking " : "Answer ")
                  << Json(text).dump() << std::endl;
    }, usage);
    std::cout << "Stream completed (missing counts shown as -1). Input " << usage.prompt
              << " output " << usage.completion << '\n';
}
}
