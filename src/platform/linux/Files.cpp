#include "host/Files.hpp"
#include "platform/linux/Descriptor.hpp"
#include <chrono>
#include <fcntl.h>
#include <sys/stat.h>
#include <stdexcept>

namespace keeb {
namespace fs = std::filesystem;
namespace {
using Error = std::runtime_error;
Version identity(const struct stat& st) {
    if (!S_ISREG(st.st_mode)) throw Error("Expected a regular file. Links and devices are unsupported.");
    return {static_cast<std::uint64_t>(st.st_size),
            {static_cast<std::uint64_t>(st.st_dev), static_cast<std::uint64_t>(st.st_ino),
             static_cast<std::uint64_t>(st.st_ctim.tv_sec), static_cast<std::uint64_t>(st.st_ctim.tv_nsec)}};
}

Descriptor directory(const fs::path& path, bool create = false) {
    constexpr int flags = O_DIRECTORY | O_RDONLY | O_CLOEXEC | O_NOFOLLOW;
    Descriptor dir(::open(path.is_absolute() ? "/" : ".", flags));
    for (const auto& part : path.parent_path().relative_path()) {
        if (create && ::mkdirat(dir.get(), part.c_str(), 0755) < 0 && errno != EEXIST)
            system_failure("Create parent");
        dir = Descriptor(::openat(dir.get(), part.c_str(), flags));
    }
    return dir;
}

void verify(int fd, const Version& expected) {
    struct stat st{};
    if (::fstat(fd, &st)) system_failure("Inspect file");
    if (identity(st) != expected) throw Error("File changed. Read it again.");
}
}

fs::path tool_path(const std::string& input) {
    if (input.empty() || input.find_first_of("\r\n") != input.npos || input.find('\0') != input.npos)
        throw Error("Use a nonempty path without line breaks or NUL.");
    fs::path path(input);
    if (path.is_absolute()) {
        auto local = path.lexically_relative(fs::current_path());
        if (!local.empty() && *local.begin() != "..") path = std::move(local);
    }
    fs::path result;
    for (const auto& part : path) {
        if (part == "..") throw Error("Path outside workspace. Use a relative path without ..");
        if (part == "." || part.empty()) continue;
        result /= part;
        if (fs::is_symlink(fs::symlink_status(result))) throw Error("Symlink refused. Use the real workspace path.");
    }
    return result.empty() ? fs::path(".") : result;
}

std::optional<Version> version(const fs::path& path) {
    struct stat st{};
    if (::lstat(path.c_str(), &st) == 0) return identity(st);
    if (errno == ENOENT) return {};
    system_failure("Inspect path");
}

std::string read_bytes(const fs::path& path, const Version& expected, std::uint64_t offset, std::size_t length) {
    auto dir = directory(path);
    Descriptor fd(::openat(dir.get(), path.filename().c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK));
    verify(fd.get(), expected);
    if (offset > expected.size || length > expected.size - offset) throw Error("Invalid file range.");
    std::string data(length, '\0');
    for (std::size_t n = 0; n < length;) {
        auto bytes = ::pread(fd.get(), data.data() + n, length - n, static_cast<off_t>(offset + n));
        if (bytes < 0 && errno == EINTR) continue;
        if (bytes <= 0) throw Error("Short read. Read the current file again.");
        n += static_cast<std::size_t>(bytes);
    }
    verify(fd.get(), expected);
    return data;
}

void publish(const fs::path& path, const std::optional<Version>& expected, const std::string& text) {
    auto parent = directory(path, !expected);
    const int dir = parent.get();
    const auto name = path.filename().string();
    const auto temp = ".keebcode-" + std::to_string(::getpid()) + "-" +
                      std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".tmp";
    if (name == temp) throw Error("Reserved temporary file name.");
    Descriptor fd(::openat(dir, temp.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644));
    struct Cleanup {
        int dir;
        const std::string& name;
        ~Cleanup() { if (dir >= 0) ::unlinkat(dir, name.c_str(), 0); }
    } cleanup{dir, temp};
    for (std::size_t n = 0; n < text.size();) {
        auto written = ::write(fd.get(), text.data() + n, text.size() - n);
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) system_failure("Write file");
        n += static_cast<std::size_t>(written);
    }
    if (expected) {
        struct stat st{};
        if (::fstatat(dir, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) || identity(st) != *expected)
            throw Error("File changed before commit. Read it again.");
        if (st.st_nlink > 1) throw Error("Multiple hard links. Refusing to replace the target.");
        if (::fchmod(fd.get(), st.st_mode & 0777)) system_failure("Preserve permissions");
        if (::renameat(dir, temp.c_str(), dir, name.c_str())) system_failure("Replace file");
        cleanup.dir = -1;
    } else {
        // Docker Desktop bind mounts can reject RENAME_NOREPLACE with EINVAL.
        // linkat publishes the completed inode only if the name is still free.
        // Cleanup removes the staging name, including on a lost create race.
        if (::linkat(dir, temp.c_str(), dir, name.c_str(), 0)) {
            if (errno == EEXIST) throw Error("Target already exists. Read it first.");
            system_failure("Create file");
        }
    }
}
}
