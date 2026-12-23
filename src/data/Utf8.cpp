#include "data/Utf8.hpp"
#include <stdexcept>

namespace keeb {
namespace {
void validate(char32_t cp) {
    if (cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
        throw std::runtime_error("Invalid Unicode scalar");
}
}

std::string utf8(char32_t cp) {
    validate(cp);
    if (cp < 128) return std::string(1, static_cast<char>(cp));
    std::string result;
    const int extra = cp < 0x800 ? 1 : cp < 0x10000 ? 2 : 3;
    const int prefix = extra == 1 ? 0xc0 : extra == 2 ? 0xe0 : 0xf0;
    result += static_cast<char>(prefix | (cp >> (6 * extra)));
    for (int i = extra - 1; i >= 0; --i)
        result += static_cast<char>(0x80 | ((cp >> (6 * i)) & 63));
    return result;
}

char32_t next_codepoint(std::string_view text, std::size_t& offset) {
    const auto lead = static_cast<unsigned char>(text.at(offset++));
    if (lead < 128) return lead;
    if (lead < 0xc2 || lead > 0xf4) throw std::runtime_error("Invalid UTF-8 lead byte");
    const int extra = lead < 0xe0 ? 1 : lead < 0xf0 ? 2 : 3;
    char32_t point = lead & (0x3f >> extra);
    for (int i = 0; i < extra; ++i) {
        auto byte = static_cast<unsigned char>(text.at(offset++));
        if ((byte & 0xc0) != 0x80) throw std::runtime_error("Invalid UTF-8 sequence");
        point = (point << 6) | (byte & 63);
    }
    if ((extra == 2 && point < 0x800) || (extra == 3 && point < 0x10000))
        throw std::runtime_error("Overlong UTF-8");
    validate(point);
    return point;
}

void validate_utf8(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) next_codepoint(text, i);
}
}
