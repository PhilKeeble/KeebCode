#pragma once
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>

namespace keeb {
struct Version {
    std::uint64_t size = 0;
    // Opaque identity and timestamp fields set by the selected OS adapter.
    std::array<std::uint64_t, 4> identity{};
    bool operator==(const Version&) const = default;
};

std::filesystem::path tool_path(const std::string& input);
std::optional<Version> version(const std::filesystem::path& path);
std::string read_bytes(const std::filesystem::path& path, const Version& expected,
                       std::uint64_t offset, std::size_t length);
void publish(const std::filesystem::path& path, const std::optional<Version>& expected,
             const std::string& text);
}
