#include "platform/windows/Windows.hpp"
#include <climits>
#include <limits>
#include <stdexcept>

namespace keeb::win {
std::wstring wide(std::string_view text) {
    if (text.empty()) return {};
    if (text.size() > INT_MAX) throw std::length_error("UTF-8 text exceeds Windows limit");
    int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                    static_cast<int>(text.size()), nullptr, 0);
    if (!length) failure("Decode UTF-8");
    std::wstring result(length, L'\0');
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                             static_cast<int>(text.size()), result.data(), length))
        failure("Decode UTF-8");
    return result;
}

std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    if (text.size() > INT_MAX) throw std::length_error("UTF-16 text exceeds Windows limit");
    int length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                                    static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    if (!length) failure("Encode UTF-8");
    std::string result(length, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                             static_cast<int>(text.size()), result.data(), length, nullptr, nullptr))
        failure("Encode UTF-8");
    return result;
}

[[noreturn]] void failure(const char* action, DWORD code) {
    throw std::system_error(static_cast<int>(code), std::system_category(), action);
}
}
