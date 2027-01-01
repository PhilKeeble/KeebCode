#include "tools/Registry.hpp"
#include <algorithm>
#include <stdexcept>

namespace keeb {
namespace {
constexpr Parameter read_args[]{{"path"}, {"start", true, true}, {"lines", true, true}, {"byte_offset", true, true}};
constexpr Parameter write_args[]{{"path"}, {"content"}};
constexpr Parameter edit_args[]{{"path"}, {"old"}, {"new"}};
constexpr Parameter search_args[]{{"query"}, {"path", true}, {"offset", true, true}};
constexpr Parameter find_args[]{{"pattern"}, {"path", true}, {"offset", true, true}};
constexpr Parameter list_args[]{{"path", true}, {"offset", true, true}};
constexpr Parameter shell_args[]{{"command"}, {"timeout_seconds", true, true}};
constexpr Parameter ask_args[]{{"question"}};
constexpr Parameter skill_args[]{{"name"}};
#ifdef _WIN32
constexpr char shell_description[] = "Run noninteractive PowerShell. No timeout unless timeout_seconds is set. Use write or edit for file changes.";
#else
constexpr char shell_description[] = "Run noninteractive Bash with pipefail. No timeout unless timeout_seconds is set. Use write or edit for file changes.";
#endif
constexpr ToolSpec specs[]{
    {"read", "Read text. start is a 1-based line, lines is a count. For PARTIAL pass next_byte_offset as byte_offset.", read_args, true},
    {"write", "Create or overwrite a whole text file.", write_args},
    {"edit", "Replace one unique exact old string. Empty new deletes it. Include nearby text to disambiguate.", edit_args},
    {"search", "Find literal text with line numbers and surrounding lines. Return absolute file paths. Optional file or directory.", search_args, true},
    {"find", "Find files by basename glob (* and ?) under an optional directory. Return absolute file paths.", find_args, true},
    {"list", "List immediate workspace entries as absolute paths. Directories end in /. Default path is the workspace root.", list_args, true},
    {"shell", shell_description, shell_args},
    {"ask_user", "Ask the user one clarifying question and pause until they answer. Use when an answer is needed to continue.", ask_args, true},
    {"read_skill", "Read the full text of an available skill by its exact name. Use it when a listed skill is relevant to the task.", skill_args, true}
};
}

const ToolSpec& tool_spec(std::string_view name) {
    auto it = std::ranges::find(specs, name, &ToolSpec::name);
    if (it == std::end(specs)) throw std::runtime_error("Unknown tool " + std::string(name));
    return *it;
}

ToolSettings tools_for_mode(ToolSettings configured, Mode mode, bool zword_active) {
    if (mode == Mode::Plan)
        std::erase_if(configured.enabled, [](const auto& name) { return !tool_spec(name).read_only; });
    if (zword_active)
        std::erase(configured.enabled, "shell");
    return configured;
}

Json::Array definitions(const ToolSettings& settings) {
    Json::Array tools;
    for (const auto& name : settings.enabled) {
        const auto& spec = tool_spec(name);
        Json properties(Json::Object{});
        Json::Array required;
        for (auto arg : spec.parameters) {
            properties[arg.name] = {{"type", arg.integer ? "integer" : "string"}};
            if (!arg.optional) required.emplace_back(arg.name);
        }
        Json parameters{{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)}};
        Json function{{"name", name}, {"description", spec.description}, {"parameters", std::move(parameters)}};
        tools.push_back({{"type", "function"}, {"function", std::move(function)}});
    }
    return tools;
}

Json arguments(const ToolSettings& settings, const std::string& name, const std::string& encoded) {
    using Error = std::runtime_error;
    if (std::ranges::find(settings.enabled, name) == settings.enabled.end())
        throw Error("Tool unavailable. Choose an enabled function.");
    auto params = tool_spec(name).parameters;
    Json args;
    try { args = Json::parse(encoded); }
    catch (const std::exception&) { throw Error("Invalid JSON. Resend arguments as one complete object."); }
    if (!args.is_object()) throw Error("Expected a JSON object.");
    for (auto arg : params) {
        if (!args.contains(arg.name)) {
            if (arg.optional) continue;
            throw Error(std::string("Missing argument ") + arg.name);
        }
        const auto& value = args.at(arg.name);
        if (arg.integer) {
            const std::string_view key = arg.name;
            const bool timeout = key == "timeout_seconds";
            int n;
            try { n = value.integer(); }
            catch (const std::exception&) {
                if (!timeout) throw Error(std::string(key) + " must be an integer.");
                n = 0;
            }
            if (timeout && n <= 0) throw Error("timeout_seconds must be a positive integer.");
            if (n < 0 || (!n && key != "offset" && key != "byte_offset"))
                throw Error("Use positive line numbers and nonnegative offsets.");
        } else if (!value.is_string() || value.string().find('\0') != std::string::npos)
            throw Error(std::string(arg.name) + " must be text without NUL bytes.");
    }
    for (const auto& [key, value] : args.object())
        if (std::ranges::none_of(params, [&](auto p) { return p.name == key; }))
            throw Error("Remove unknown argument " + key);
    return args;
}
}
