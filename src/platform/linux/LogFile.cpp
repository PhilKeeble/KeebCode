#include "host/LogFile.hpp"
#include "platform/linux/Descriptor.hpp"
#include <algorithm>
#include <array>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>

namespace keeb {
struct LogFile::State {
    Descriptor fd;
    explicit State(int handle) : fd(handle) {}
};

LogFile::LogFile(const std::filesystem::path& path, std::optional<std::uintmax_t> size)
    : state_(std::make_unique<State>(::open(path.c_str(), O_APPEND | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK |
                 (size ? O_RDWR : O_WRONLY | O_CREAT | O_EXCL), 0600))) {
    if (::flock(state_->fd.get(), LOCK_EX | LOCK_NB)) system_failure("Session already open");
    struct stat info{};
    if (::fstat(state_->fd.get(), &info)) system_failure("Check history file");
    if (!S_ISREG(info.st_mode) || info.st_nlink != 1 ||
        (size && *size != static_cast<std::uintmax_t>(info.st_size)))
        throw std::runtime_error("History file changed. Reopen /history.");
}

LogFile::~LogFile() = default;
LogFile::LogFile(LogFile&&) noexcept = default;
LogFile& LogFile::operator=(LogFile&&) noexcept = default;

void LogFile::append(std::string_view line) {
    while (!line.empty()) {
        auto written = ::write(state_->fd.get(), line.data(), line.size());
        if (written < 0 && errno == EINTR) continue;
        if (written <= 0) system_failure("Append history");
        line.remove_prefix(static_cast<std::size_t>(written));
    }
}

std::filesystem::path LogFile::preserve_tail(const std::filesystem::path& path,
                                             std::uintmax_t size, std::string_view fragment) {
    // Playback ran without a lock. Recheck the bytes on the locked descriptor.
    if (fragment.empty() || fragment.size() >= size) throw std::runtime_error("Invalid history fragment");
    const auto start = static_cast<off_t>(size - fragment.size());
    std::array<char, 8192> buffer;
    for (std::size_t offset = 0; offset < fragment.size();) {
        const auto chunk = fragment.substr(offset, buffer.size());
        auto n = ::pread(state_->fd.get(), buffer.data(), chunk.size(), start + static_cast<off_t>(offset));
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) system_failure("Verify history fragment");
        if (!n || !std::equal(buffer.data(), buffer.data() + n, chunk.begin()))
            throw std::runtime_error("History file changed. Reopen /history.");
        offset += static_cast<std::size_t>(n);
    }

    // A second crash must leave the fragment in at least one durable file.
    std::filesystem::path backup;
    std::optional<LogFile> copy;
    for (int index = 0; !copy; ++index) {
        backup = path.string() + (index ? "." + std::to_string(index) : "") + ".partial";
        try { copy.emplace(backup, std::nullopt); }
        catch (const std::system_error& e) {
            if (e.code() != std::errc::file_exists || index >= 100) throw;
        }
    }
    copy->append(fragment);
    if (::fsync(copy->state_->fd.get())) system_failure("Save history fragment");
    Descriptor directory(::open(path.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
    if (::fsync(directory.get())) system_failure("Save history directory");
    if (::ftruncate(state_->fd.get(), start)) system_failure("Remove saved history fragment");
    return backup;
}
}
