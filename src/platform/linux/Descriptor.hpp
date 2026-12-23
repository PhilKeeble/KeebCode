#pragma once
#include <cerrno>
#include <system_error>
#include <unistd.h>
#include <utility>

namespace keeb {
[[noreturn]] inline void system_failure(const char* operation) {
    throw std::system_error(errno, std::generic_category(), operation);
}

class Descriptor {
public:
    explicit Descriptor(int fd) : fd_(fd) {
        if (fd < 0) system_failure("Open");
    }
    Descriptor(Descriptor&& other) noexcept : fd_(std::exchange(other.fd_, -1)) {}
    Descriptor& operator=(Descriptor other) noexcept { std::swap(fd_, other.fd_); return *this; }
    ~Descriptor() { if (fd_ >= 0) ::close(fd_); }
    int get() const { return fd_; }
private:
    int fd_;
};
}
