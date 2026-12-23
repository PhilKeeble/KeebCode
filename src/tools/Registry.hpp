#pragma once
#include "config/Settings.hpp"
#include "data/Json.hpp"
#include <span>
#include <string_view>

namespace keeb {
enum class Mode { Execute, Plan };

struct Parameter {
    const char* name;
    bool optional = false, integer = false;
};
struct ToolSpec {
    std::string_view name;
    const char* description;
    std::span<const Parameter> parameters;
    bool read_only = false;
};
const ToolSpec& tool_spec(std::string_view name);
ToolSettings tools_for_mode(ToolSettings configured, Mode mode, bool zword_active);
Json::Array definitions(const ToolSettings& settings);
Json arguments(const ToolSettings& settings, const std::string& name, const std::string& encoded);
}
