#include "tools/Tools.hpp"
#include "host/Process.hpp"
#include "data/Utf8.hpp"
#include <stdexcept>

namespace keeb {
std::string shell_command_error(std::string_view line) {
    if (line.find_first_not_of(" \r\t\n") == line.npos || line.find('\0') != line.npos)
        return "ERROR supply a nonempty shell command";
    return {};
}

Result command(const std::string& line, std::optional<int> timeout, std::size_t limit,
               std::stop_token stop, const Display& show, ShellProcess& process) {
    if (auto error = shell_command_error(line); !error.empty()) return {false, error};
    std::string output;
    std::size_t total = 0;
    int code = -1;
    std::string failure;
    try {
        code = process.run(line, timeout, stop, [&](std::string_view data) {
            total += data.size();
            show(Kind::Output, std::string(data));
            if (output.size() < limit) output += data.substr(0, limit - output.size());
        });
    } catch (const std::exception& e) { failure = e.what(); }
    std::string status = failure.empty() ? "shell exit=" + std::to_string(code) : "shell " + failure;
    if (code == 126) status += " Command not executable.";
    else if (code == 127) status += " Command unavailable. Check installed programs.";
    else if (code > 0 && !total) status += " No output. Check the command and its arguments.";
    if (!limit) return {code == 0, (code == 0 ? "OK " : "ERROR ") + status};
    if (output.size() > limit - 160) {
        auto end = limit - 160;
        while (end && (static_cast<unsigned char>(output[end]) & 0xc0) == 0x80) --end;
        output.resize(end);
    }
    try { validate_utf8(output); }
    catch (const std::exception&) { return {false, "ERROR " + status + " Non-UTF-8 output. Request text only."}; }
    if (output.size() < total) {
        status = "next_offset=" + std::to_string(output.size()) + " " + status + " of " +
                 std::to_string(total) + " bytes. Narrow command or page output.";
        return {code == 0, (code ? "ERROR PARTIAL " : "PARTIAL ") + status + "\n" + output};
    }
    return {code == 0, (code ? "ERROR " : "OK ") + status + "\n" + output};
}
}
