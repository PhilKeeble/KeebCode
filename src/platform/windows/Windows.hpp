#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <string>
#include <string_view>
#include <system_error>

namespace keeb::win {
class Handle {
public:
    Handle() = default;
    explicit Handle(HANDLE handle) : value_(handle) {}
    ~Handle() { reset(); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    Handle(Handle&& other) noexcept : value_(other.release()) {}
    Handle& operator=(Handle&& other) noexcept {
        if (this != &other) reset(other.release());
        return *this;
    }
    HANDLE get() const { return value_; }
    explicit operator bool() const { return value_ && value_ != INVALID_HANDLE_VALUE; }
    HANDLE release() { auto result = value_; value_ = nullptr; return result; }
    void reset(HANDLE next = nullptr) {
        if (*this) CloseHandle(value_);
        value_ = next;
    }
private:
    HANDLE value_ = nullptr;
};

std::wstring wide(std::string_view utf8);
std::string utf8(std::wstring_view wide);
[[noreturn]] void failure(const char* action, DWORD code = GetLastError());
}
