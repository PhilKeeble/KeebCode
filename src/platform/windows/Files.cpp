#include "host/Files.hpp"
#include "platform/windows/Windows.hpp"
#include <algorithm>
#include <atomic>
#include <climits>
#include <stdexcept>

namespace keeb {
namespace fs = std::filesystem;
namespace {
using Error = std::runtime_error;
constexpr DWORD shared = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;

win::Handle open_file(const fs::path& path, DWORD access) {
    win::Handle file(CreateFileW(path.c_str(), access, shared, nullptr, OPEN_EXISTING,
                                 FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) win::failure("Open file");
    return file;
}

Version identity(HANDLE file) {
    if (GetFileType(file) != FILE_TYPE_DISK) throw Error("Expected a regular file. Devices are unsupported.");
    BY_HANDLE_FILE_INFORMATION info{};
    if (!GetFileInformationByHandle(file, &info)) win::failure("Inspect file");
    if (info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
        throw Error("Expected a regular file. Links and directories are unsupported.");
    return {(std::uint64_t(info.nFileSizeHigh) << 32) | info.nFileSizeLow,
            {info.dwVolumeSerialNumber,
             (std::uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
             (std::uint64_t(info.ftLastWriteTime.dwHighDateTime) << 32) |
                 info.ftLastWriteTime.dwLowDateTime,
             info.nNumberOfLinks}};
}

void verify(HANDLE file, const Version& expected) {
    if (identity(file) != expected) throw Error("File changed. Read it again.");
}

void check_components(const fs::path& path) {
    fs::path current;
    for (const auto& part : path) {
        current /= part;
        if (current == current.root_path()) continue;
        DWORD attributes = GetFileAttributesW(current.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            throw Error("Link or junction refused. Use the real path.");
    }
}

struct Temporary {
    fs::path path;
    ~Temporary() { if (!path.empty()) DeleteFileW(path.c_str()); }
};
}

fs::path tool_path(const std::string& input) {
    if (input.empty() || input.find_first_of("\r\n") != input.npos || input.find('\0') != input.npos)
        throw Error("Use a nonempty path without line breaks or NUL.");
    fs::path path(win::wide(input));
    if (path.is_absolute()) {
        auto local = path.lexically_relative(fs::current_path());
        if (!local.empty() && *local.begin() != L"..") path = std::move(local);
    }
    fs::path result;
    for (const auto& part : path) {
        if (part == L"..") throw Error("Path outside workspace. Use a path without ..");
        if (part == L"." || part.empty()) continue;
        result /= part;
    }
    if (result.empty()) result = L".";
    check_components(result);
    return result;
}

std::optional<Version> version(const fs::path& path) {
    auto file = win::Handle(CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, shared, nullptr,
                                        OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (!file) {
        auto error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND || error == ERROR_PATH_NOT_FOUND) return {};
        win::failure("Inspect path", error);
    }
    return identity(file.get());
}

std::string read_bytes(const fs::path& path, const Version& expected,
                       std::uint64_t offset, std::size_t length) {
    auto file = open_file(path, GENERIC_READ);
    verify(file.get(), expected);
    if (offset > expected.size || length > expected.size - offset || offset > LLONG_MAX)
        throw Error("Invalid file range.");
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(file.get(), position, nullptr, FILE_BEGIN)) win::failure("Seek file");
    std::string text(length, '\0');
    for (std::size_t n = 0; n < length;) {
        DWORD count = 0;
        auto chunk = static_cast<DWORD>(std::min<std::size_t>(length - n, 1 << 20));
        if (!ReadFile(file.get(), text.data() + n, chunk, &count, nullptr)) win::failure("Read file");
        if (!count) throw Error("Short read. Read the current file again.");
        n += count;
    }
    verify(file.get(), expected);
    return text;
}

void publish(const fs::path& path, const std::optional<Version>& expected, const std::string& text) {
    auto parent = path.parent_path();
    if (parent.empty()) parent = L".";
    if (!expected) fs::create_directories(parent);
    check_components(parent);
    static std::atomic<std::uint64_t> sequence{};
    Temporary temp{parent / (L".keebcode-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
                             std::to_wstring(++sequence) + L".tmp")};
    auto file = win::Handle(CreateFileW(temp.path.c_str(), GENERIC_WRITE, 0, nullptr,
                                        CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!file) win::failure("Create temporary file");
    for (std::size_t n = 0; n < text.size();) {
        DWORD count = 0;
        auto chunk = static_cast<DWORD>(std::min<std::size_t>(text.size() - n, 1 << 20));
        if (!WriteFile(file.get(), text.data() + n, chunk, &count, nullptr)) win::failure("Write file");
        if (!count) throw Error("Short write. Check available space.");
        n += count;
    }
    if (!FlushFileBuffers(file.get())) win::failure("Flush file");
    file.reset();
    if (expected) {
        auto current = version(path);
        if (!current || *current != *expected) throw Error("File changed before commit. Read it again.");
        if (current->identity[3] > 1) throw Error("Multiple hard links. Refusing to replace the target.");
        if (!ReplaceFileW(path.c_str(), temp.path.c_str(), nullptr,
                          REPLACEFILE_IGNORE_MERGE_ERRORS, nullptr, nullptr))
            win::failure("Replace file");
    } else if (!MoveFileExW(temp.path.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH)) {
        if (GetLastError() == ERROR_ALREADY_EXISTS || GetLastError() == ERROR_FILE_EXISTS)
            throw Error("Target already exists. Read it first.");
        win::failure("Create file");
    }
    temp.path.clear();
}
}
