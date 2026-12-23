#include "host/Paths.hpp"
#include <cstdlib>
#include <stdexcept>

namespace keeb {
std::filesystem::path app_directory() {
    const auto* home = std::getenv("HOME");
    if (!home || !*home) throw std::runtime_error("HOME is unset");
    return std::filesystem::path(home) / ".keebcode";
}
}
