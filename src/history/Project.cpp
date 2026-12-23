#include "history/Project.hpp"
#include <algorithm>
#include <string>

namespace keeb {
std::string project_history_prefix(std::string_view workspace) {
    std::string name(workspace);
    std::replace(name.begin(), name.end(), '\\', '/');
    while (name.size() > 1 && name.back() == '/') name.pop_back();
    const auto slash = name.find_last_of('/');
    if (slash != name.npos) name.erase(0, slash + 1);
    std::string normalized;
    bool invalid = false;
    for (unsigned char c : name) {
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '.' || c == '-') {
            normalized += static_cast<char>(c);
            invalid = false;
        } else if (!invalid) {
            normalized += '_';
            invalid = true;
        }
    }
    if (normalized.empty() || normalized == "." || normalized == "..") normalized = "project";
    return normalized + "-";
}
}
