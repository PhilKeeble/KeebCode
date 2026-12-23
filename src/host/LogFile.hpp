#pragma once
#include <filesystem>
#include <memory>
#include <optional>
#include <string_view>

namespace keeb {
class LogFile {
public:
    // A missing expected size requests exclusive creation.
    LogFile(const std::filesystem::path& path, std::optional<std::uintmax_t> size);
    ~LogFile();
    LogFile(LogFile&&) noexcept;
    LogFile& operator=(LogFile&&) noexcept;
    LogFile(const LogFile&) = delete;
    LogFile& operator=(const LogFile&) = delete;
    void append(std::string_view line);
    std::filesystem::path preserve_tail(const std::filesystem::path& path,
                                        std::uintmax_t size, std::string_view fragment);
private:
    struct State;
    std::unique_ptr<State> state_;
};
}
