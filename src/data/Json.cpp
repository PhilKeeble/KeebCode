#include "data/Json.hpp"
#include "data/Utf8.hpp"
#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace keeb {
namespace {
[[noreturn]] void invalid() { throw std::runtime_error("Invalid or unsupported JSON value"); }

void quote(std::string_view text, std::string& out) {
    validate_utf8(text);
    constexpr char hex[] = "0123456789abcdef";
    out += '"';
    for (unsigned char c : text) {
        if (c < 32 || c == 127) {
            out += "\\u00";
            out += hex[c >> 4];
            out += hex[c & 15];
        } else {
            if (c == '"' || c == '\\') out += '\\';
            out += static_cast<char>(c);
        }
    }
    out += '"';
}

class Reader {
public:
    explicit Reader(std::string_view source) : source_(source) {}
    Json read() {
        auto result = value(0);
        spaces();
        if (!source_.empty()) invalid();
        return result;
    }

private:
    std::string_view source_;

    void spaces() {
        auto start = source_.find_first_not_of(" \t\r\n");
        source_.remove_prefix(start == source_.npos ? source_.size() : start);
    }
    char peek() const { return source_.empty() ? '\0' : source_.front(); }
    char take() {
        if (source_.empty()) invalid();
        auto ch = peek();
        source_.remove_prefix(1);
        return ch;
    }
    bool consume(std::string_view prefix) {
        if (!source_.starts_with(prefix)) return false;
        source_.remove_prefix(prefix.size());
        return true;
    }

    unsigned hex4() {
        if (source_.size() < 4) invalid();
        unsigned result = 0;
        auto [end, error] = std::from_chars(source_.data(), source_.data() + 4, result, 16);
        if (error != std::errc{} || end != source_.data() + 4) invalid();
        source_.remove_prefix(4);
        return result;
    }
    std::string string() {
        if (take() != '"') invalid();
        std::string out;
        while (peek() != '"') {
            char c = take();
            if (static_cast<unsigned char>(c) < 32) invalid();
            if (c != '\\') { out += c; continue; }
            switch (c = take()) {
                case '"': case '/': case '\\': out += c; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case 'u': {
                    auto cp = hex4();
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (!consume("\\u")) invalid();
                        auto low = hex4();
                        if (low < 0xdc00 || low > 0xdfff) invalid();
                        cp = 0x10000 + (cp - 0xd800) * 1024 + low - 0xdc00;
                    }
                    out += utf8(cp);
                    break;
                }
                default: invalid();
            }
        }
        take();
        validate_utf8(out);
        return out;
    }

    void digits() {
        if (peek() < '0' || peek() > '9') invalid();
        while (peek() >= '0' && peek() <= '9') take();
    }
    Json number() {
        auto start = source_.data();
        consume("-");
        if (!consume("0")) digits();
        if (consume(".")) digits();
        if (consume("e") || consume("E")) {
            if (!consume("+")) consume("-");
            digits();
        }
        double v = 0;
        auto [end, error] = std::from_chars(start, source_.data(), v);
        if (error != std::errc{} || end != source_.data() || !std::isfinite(v)) invalid();
        return v;
    }

    Json value(unsigned depth) {
        if (depth > 64) invalid();
        spaces();
        if (consume("null")) return {};
        if (consume("false")) return false;
        if (consume("true")) return true;
        if (peek() == '"') return string();
        if (consume("[")) {
            Json::Array items;
            spaces();
            if (!consume("]")) {
                do {
                    items.push_back(value(depth + 1));
                    spaces();
                } while (consume(","));
                if (!consume("]")) invalid();
            }
            return items;
        }
        if (consume("{")) {
            Json::Object members;
            spaces();
            if (!consume("}")) {
                do {
                    spaces();
                    auto key = string();
                    spaces();
                    if (!consume(":")) invalid();
                    if (!members.emplace(std::move(key), value(depth + 1)).second) invalid();
                    spaces();
                } while (consume(","));
                if (!consume("}")) invalid();
            }
            return members;
        }
        return number();
    }
};
}

Json Json::parse(std::string_view text) { return Reader(text).read(); }

int Json::integer() const {
    auto n = number();
    if (!std::isfinite(n) || std::trunc(n) != n || n > std::numeric_limits<int>::max() ||
        n < std::numeric_limits<int>::min()) invalid();
    return static_cast<int>(n);
}

std::string Json::dump() const {
    std::string result;
    write(result);
    return result;
}

void Json::write(std::string& out) const {
    if (is_null()) out += "null";
    else if (auto b = std::get_if<bool>(&value_)) out += *b ? "true" : "false";
    else if (auto number = std::get_if<double>(&value_)) {
        char buffer[64];
        auto [end, error] = std::to_chars(buffer, buffer + sizeof buffer, *number);
        if (error != std::errc{} || !std::isfinite(*number)) invalid();
        out.append(buffer, end);
    } else if (is_string()) quote(string(), out);
    else if (is_object()) {
        out += '{';
        bool first = true;
        for (const auto& [key, item] : object()) {
            if (!first) out += ',';
            first = false;
            quote(key, out);
            out += ':';
            item.write(out);
        }
        out += '}';
    } else {
        out += '[';
        bool first = true;
        for (const auto& item : array()) {
            if (!first) out += ',';
            first = false;
            item.write(out);
        }
        out += ']';
    }
}
}
