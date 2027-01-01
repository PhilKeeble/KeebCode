#pragma once
#include "config/Settings.hpp"
#include "data/Json.hpp"
#include <span>
#include <string_view>

namespace keeb {
enum class Mode { Execute, Plan };
enum class ParameterType { Text, Integer, Boolean };

struct Parameter {
    const char* name;
    bool optional = false;
    ParameterType type = ParameterType::Text;
};
struct ToolSpec {
    std::string_view name;
    const char* description;
    std::span<const Parameter> parameters;
    bool read_only = false;
    bool web = false;
};
const ToolSpec& tool_spec(std::string_view name);
bool has_web_tools(const ToolSettings& settings);
ToolSettings tools_for_mode(ToolSettings configured, Mode mode, bool zword_active, bool web_enabled);
Json::Array definitions(const ToolSettings& settings);
Json arguments(const ToolSettings& settings, const std::string& name, const std::string& encoded);
}
