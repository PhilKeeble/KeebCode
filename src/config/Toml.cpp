#include "config/Toml.hpp"
#include "data/Utf8.hpp"
#include <fstream>
#include <stdexcept>
#include <utility>

namespace keeb {
namespace {
using Text = std::string_view;
Text trim(Text s) {
    const auto start = s.find_first_not_of(" \t\r");
    if (start == Text::npos) return {};
    return s.substr(start, s.find_last_not_of(" \t\r") - start + 1);
}

Text uncomment(Text s) {
    bool quoted = false;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (quoted && s[i] == '\\') ++i;
        else if (s[i] == '"') quoted = !quoted;
        else if (s[i] == '#' && !quoted) return s.substr(0, i);
    }
    return s;
}

std::string name(Text s) {
    s = trim(s);
    if (s.empty() || s.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_") != Text::npos)
        throw std::runtime_error("Expected a simple TOML name");
    return std::string(s);
}

Json scalar(Text value) {
    // For this subset, double quoted strings, booleans and arrays share JSON syntax.
    if (value.empty() || value.front() == '{' || value == "null")
        throw std::runtime_error("Unsupported TOML value");
    if (value.front() == '"' || value.front() == '[') return Json::parse(value);
    std::string number;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '_') number += value[i];
        else if (!i || i + 1 == value.size() || value[i-1] < '0' || value[i-1] > '9' ||
                 value[i+1] < '0' || value[i+1] > '9')
            throw std::runtime_error("Invalid numeric separator");
    }
    return Json::parse(number);
}
}

void Table::insert(std::string key, Json value) {
    if (!values_.emplace(key, std::move(value)).second)
        throw std::runtime_error("Duplicate key " + Json(key).dump());
    keys_.push_back(std::move(key));
}

Tables parse_toml(std::istream& input) {
    Tables tables;
    Table* table = nullptr;
    std::string raw;
    int line = 0;
    try {
        while (std::getline(input, raw)) {
            ++line;
            if (line == 1 && raw.starts_with("\xef\xbb\xbf")) raw.erase(0, 3);
            auto s = trim(uncomment(raw));
            if (s.empty()) continue;
            if (s.size() > 1 && s.starts_with('[') && s.ends_with(']')) {
                auto [it, inserted] = tables.try_emplace(name(s.substr(1, s.size() - 2)));
                if (!inserted) throw std::runtime_error("Repeated table");
                table = &it->second;
                continue;
            }
            auto separator = s.find('=');
            if (!table || separator == Text::npos) throw std::runtime_error("Expected table and key = value");
            auto key_text = trim(s.substr(0, separator));
            auto key = key_text.starts_with('"') ? Json::parse(key_text).string() : name(key_text);
            auto value = trim(s.substr(separator + 1));
            Json parsed;
            if (value == "\"\"\"") {
                std::string prompt;
                bool closed = false;
                while (std::getline(input, raw)) {
                    ++line;
                    if (trim(raw) == "\"\"\"") { closed = true; break; }
                    if (raw.ends_with('\r')) raw.pop_back();
                    prompt += raw + '\n';
                }
                if (!closed) throw std::runtime_error("Unclosed multiline string");
                validate_utf8(prompt);
                parsed = std::move(prompt);
            } else parsed = scalar(value);
            table->insert(std::move(key), std::move(parsed));
        }
        if (input.bad()) throw std::runtime_error("Read failure");
    } catch (const std::exception& error) {
        throw std::runtime_error("Line " + std::to_string(line) + " " + error.what());
    }
    return tables;
}

Tables load_toml(const std::filesystem::path& path) {
    std::ifstream input(path);
    if (!input || std::filesystem::file_size(path) > 1024 * 1024)
        throw std::runtime_error("Missing or oversized file " + path.string());
    try { return parse_toml(input); }
    catch (const std::exception& e) { throw std::runtime_error(path.string() + " " + e.what()); }
}
}
