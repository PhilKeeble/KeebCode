#pragma once

#include "data/Json.hpp"
#include <filesystem>
#include <istream>
#include <map>
#include <string>
#include <vector>

namespace keeb {
// Lookups use the JSON map, but consumers such as HTTP headers need file order.
class Table {
public:
    void insert(std::string key, Json value);
    bool contains(const std::string& key) const { return values_.contains(key); }
    const Json& at(const std::string& key) const { return values_.at(key); }
    const std::vector<std::string>& keys() const { return keys_; }
private:
    Json::Object values_;
    std::vector<std::string> keys_;
};
using Tables = std::map<std::string, Table>;
Tables parse_toml(std::istream& input);
Tables load_toml(const std::filesystem::path& path);
}
