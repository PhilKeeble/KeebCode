#pragma once

#include "data/Json.hpp"
#include <filesystem>
#include <istream>

namespace keeb {
using Table = Json::Object;
using Tables = std::map<std::string, Table>;
Tables parse_toml(std::istream& input);
Tables load_toml(const std::filesystem::path& path);
}
