#include "host/CellWidth.hpp"
#include <cwchar>

namespace keeb {
int cell_width(char32_t codepoint) {
    auto width = ::wcwidth(static_cast<wchar_t>(codepoint));
    return width < 0 ? 0 : width;
}
}
