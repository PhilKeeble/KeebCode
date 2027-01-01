#pragma once

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace keeb {
class Json {
public:
    using Array = std::vector<Json>;
    using Object = std::map<std::string, Json, std::less<>>;
    Json() = default;
    Json(bool v) : value_(v) {}
    Json(int v) : value_(double(v)) {}
    Json(double v) : value_(v) {}
    Json(std::string v) : value_(std::move(v)) {}
    Json(const char* v) : value_(std::string(v)) {}
    Json(Array v) : value_(std::move(v)) {}
    Json(Object v) : value_(std::move(v)) {}
    Json(std::initializer_list<Object::value_type> items) : value_(Object(items)) {}

    static Json parse(std::string_view text);
    std::string dump() const;
    bool operator==(const Json&) const = default;
    bool is_null() const { return std::holds_alternative<std::monostate>(value_); }
    bool is_object() const { return std::holds_alternative<Object>(value_); }
    bool is_bool() const { return std::holds_alternative<bool>(value_); }
    bool is_string() const { return std::holds_alternative<std::string>(value_); }
    bool contains(std::string_view key) const { return is_object() && object().contains(key); }
    const Object& object() const { return std::get<Object>(value_); }
    const Array& array() const { return std::get<Array>(value_); }
    const std::string& string() const { return std::get<std::string>(value_); }
    bool boolean() const { return std::get<bool>(value_); }
    double number() const { return std::get<double>(value_); }
    int integer() const;
    const Json& at(const std::string& key) const { return object().at(key); }
    Json& operator[](const std::string& key) { return std::get<Object>(value_)[key]; }

private:
    std::variant<std::monostate, bool, double, std::string, Array, Object> value_;
    void write(std::string& out) const;
};
}
