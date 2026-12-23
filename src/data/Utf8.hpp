#pragma once
#include <cstdint>
#include <string>
#include <string_view>

namespace keeb {
std::string utf8(char32_t point);
char32_t next_codepoint(std::string_view text, std::size_t& offset);
void validate_utf8(std::string_view text);
}
