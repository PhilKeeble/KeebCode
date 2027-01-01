#include "tools/Tools.hpp"
#include "tools/Registry.hpp"
#include <cerrno>
#include <stdexcept>
#include <system_error>

namespace keeb {
namespace {
std::string file_error(const std::system_error& error) {
    const auto& code = error.code();
    std::string operation = error.what();
    const auto reason = code.message();
    const auto suffix = ": " + reason;
    if (operation.ends_with(suffix)) operation.resize(operation.size() - suffix.size());
    auto explain = [&](const std::string& name, const char* hint) {
        return operation + " failed (" + name + "): " + reason + ". " + hint;
    };
    switch (code.value()) {
        case EROFS: return explain("EROFS", "Read-only path. Choose a writable path.");
        case EBUSY: return explain("EBUSY", "Mounted or busy file. Choose another writable path.");
        case EACCES: return explain("EACCES", "Check the parent directory.");
        case EPERM: return explain("EPERM", "Permission denied. Check the parent directory.");
        case ENOTDIR: return explain("ENOTDIR", "Parent is not a directory. Check the path.");
        case ENOSPC: return explain("ENOSPC", "No space left. Check available storage.");
        case EINVAL: return explain("EINVAL", "Check the filename and filesystem support.");
        case EOPNOTSUPP: return explain("EOPNOTSUPP", "Check the filename and filesystem support.");
        case ENAMETOOLONG: return explain("ENAMETOOLONG", "Check the filename and filesystem support.");
        default: return explain(std::to_string(code.value()), "Check the path and filesystem.");
    }
}
}

Result run_tool(const Call& call, const ToolSettings& settings, std::size_t limit,
                std::stop_token stop, const Display& show, ShellProcess& process,
                const SkillCatalog& catalog, const std::filesystem::path& skills_root,
                web::State& web_state, const SearchObserver& progress) {
    std::string location;
    try {
        auto args = arguments(settings, call.name, call.arguments);
        if (args.contains("path")) location = args.at("path").dump() + " ";
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        if (call.name == "shell") {
            std::optional<int> timeout;
            if (args.contains("timeout_seconds")) timeout = args.at("timeout_seconds").integer();
            return command(args.at("command").string(), timeout, limit, stop, show, process);
        }
        if (call.name == "read") return {true, read_text(args, limit, stop)};
        if (call.name == "write" || call.name == "edit")
            return {true, change_text(call.name == "edit", args, show)};
        if (call.name == "read_skill") return {true, read_skill_text(args, catalog, skills_root, stop)};
        if (call.name == "web_search")
            return {true, web::search(web_state, args, settings, limit, stop,
                [&](const std::string& message) { show(Kind::Output, message); })};
        if (call.name == "web_fetch")
            return {true, web::fetch(args, web_state.links, settings.web_fetch_headers, limit, stop)};
        return {true, browse(call.name, args, limit, settings.search_context, stop, progress)};
    } catch (const std::system_error& e) {
        return {false, "ERROR " + call.name + " " + location + file_error(e)};
    } catch (const std::exception& e) {
        return {false, "ERROR " + call.name + " " + location + e.what()};
    }
}
}
