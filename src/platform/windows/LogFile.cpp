#include "host/LogFile.hpp"
#include "platform/windows/Windows.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>

namespace keeb {
struct LogFile::State {
    win::Handle file;
    OVERLAPPED lock{};
    explicit State(HANDLE handle) : file(handle) {
        lock.OffsetHigh = 0x7fffffff;
        if (!LockFileEx(file.get(), LOCKFILE_EXCLUSIVE_LOCK | LOCKFILE_FAIL_IMMEDIATELY,
                        0, 1, 0, &lock)) win::failure("Session already open");
    }
    ~State() { UnlockFileEx(file.get(), 0, 1, 0, &lock); }
};

LogFile::LogFile(const std::filesystem::path& path, std::optional<std::uintmax_t> size) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
        size ? OPEN_EXISTING : CREATE_NEW, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        auto code = GetLastError();
        if (!size && (code == ERROR_FILE_EXISTS || code == ERROR_ALREADY_EXISTS))
            throw std::system_error(std::make_error_code(std::errc::file_exists), "Session file exists");
        win::failure("Open history file", code);
    }
    state_ = std::make_unique<State>(file);
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER length{};
    if (!GetFileInformationByHandle(state_->file.get(), &info) ||
        !GetFileSizeEx(state_->file.get(), &length)) win::failure("Check history file");
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT) ||
        info.nNumberOfLinks != 1 || (size && *size != static_cast<std::uintmax_t>(length.QuadPart)))
        throw std::runtime_error("History file changed. Reopen /history.");
}

LogFile::~LogFile() = default;
LogFile::LogFile(LogFile&&) noexcept = default;
LogFile& LogFile::operator=(LogFile&&) noexcept = default;

void LogFile::append(std::string_view line) {
    LARGE_INTEGER end{};
    if (!SetFilePointerEx(state_->file.get(), end, nullptr, FILE_END)) win::failure("Seek history end");
    while (!line.empty()) {
        DWORD count = 0;
        auto chunk = static_cast<DWORD>(std::min<std::size_t>(line.size(), 1 << 20));
        if (!WriteFile(state_->file.get(), line.data(), chunk, &count, nullptr)) win::failure("Append history");
        if (!count) throw std::runtime_error("Short history write");
        line.remove_prefix(count);
    }
}

std::filesystem::path LogFile::preserve_tail(const std::filesystem::path& path,
                                             std::uintmax_t size, std::string_view fragment) {
    if (fragment.empty() || fragment.size() >= size) throw std::runtime_error("Invalid history fragment");
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(size - fragment.size());
    if (!SetFilePointerEx(state_->file.get(), position, nullptr, FILE_BEGIN))
        win::failure("Seek history fragment");
    std::array<char, 8192> buffer{};
    for (std::size_t offset = 0; offset < fragment.size();) {
        auto chunk = fragment.substr(offset, buffer.size());
        DWORD count = 0;
        if (!ReadFile(state_->file.get(), buffer.data(), static_cast<DWORD>(chunk.size()),
                      &count, nullptr)) win::failure("Verify history fragment");
        if (!count || !std::equal(buffer.data(), buffer.data() + count, chunk.begin()))
            throw std::runtime_error("History file changed. Reopen /history.");
        offset += count;
    }
    std::filesystem::path backup;
    std::optional<LogFile> copy;
    for (int index = 0; !copy; ++index) {
        backup = std::filesystem::path(path.wstring() +
            (index ? L"." + std::to_wstring(index) : L"") + L".partial");
        try { copy.emplace(backup, std::nullopt); }
        catch (const std::system_error& e) {
            if (e.code() != std::errc::file_exists || index >= 100) throw;
        }
    }
    copy->append(fragment);
    if (!FlushFileBuffers(copy->state_->file.get())) win::failure("Save history fragment");
    position.QuadPart = static_cast<LONGLONG>(size - fragment.size());
    if (!SetFilePointerEx(state_->file.get(), position, nullptr, FILE_BEGIN) ||
        !SetEndOfFile(state_->file.get())) win::failure("Remove saved history fragment");
    return backup;
}
}
