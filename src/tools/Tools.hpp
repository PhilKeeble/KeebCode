#pragma once
#include "core/Session.hpp"
#include "core/Skills.hpp"
#include "config/Settings.hpp"
#include "data/Json.hpp"
#include "tools/Web.hpp"
#include <functional>
#include <optional>
#include <stop_token>

namespace keeb {
class ShellProcess;
using Display = std::function<void(Kind, const std::string&)>;

struct Result {
    bool success;
    std::string text;
};

std::string diff(const std::string& path, std::string_view before, std::string_view after,
                 bool created = false, bool removed = false);
std::string browse(const std::string& name, const Json& args, std::size_t limit,
                   int context, std::stop_token stop);
std::string shell_command_error(std::string_view line);
Result command(const std::string& line, std::optional<int> timeout, std::size_t limit,
               std::stop_token stop, const Display& show, ShellProcess& process);
std::string read_text(const Json& args, std::size_t limit, std::stop_token stop);
std::string change_text(bool edit, const Json& args, const Display& show);
std::string read_skill_text(const Json& args, const SkillCatalog& catalog,
                            const std::filesystem::path& root, std::stop_token stop = {});
Result run_tool(const Call& call, const ToolSettings& settings, std::size_t limit,
                std::stop_token stop, const Display& show, ShellProcess& process,
                const SkillCatalog& catalog, const std::filesystem::path& skills_root,
                web::State& web_state);
}
