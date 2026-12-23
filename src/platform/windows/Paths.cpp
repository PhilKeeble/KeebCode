#include "host/Paths.hpp"
#include "platform/windows/Windows.hpp"
#include <stdexcept>

namespace keeb {
std::filesystem::path app_directory() {
    DWORD length = GetEnvironmentVariableW(L"USERPROFILE", nullptr, 0);
    if (!length) throw std::runtime_error("USERPROFILE is unset");
    std::wstring home(length, L'\0');
    auto used = GetEnvironmentVariableW(L"USERPROFILE", home.data(), length);
    if (!used || used >= length) win::failure("Read USERPROFILE");
    home.resize(used);
    return std::filesystem::path(home) / L".keebcode";
}
}
