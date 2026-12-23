#include "host/CellWidth.hpp"
#include <windows.h>

namespace keeb {
int cell_width(char32_t cp) {
    if (cp < 32 || (cp >= 127 && cp <= 159) || cp == 0x200d ||
        (cp >= 0xfe00 && cp <= 0xfe0f)) return 0;
    if (cp <= 0xffff) {
        wchar_t character = static_cast<wchar_t>(cp);
        WORD kind = 0;
        if (GetStringTypeW(CT_CTYPE3, &character, 1, &kind) && (kind & C3_NONSPACING)) return 0;
    }
    if ((cp >= 0x1100 && cp <= 0x115f) || cp == 0x2329 || cp == 0x232a ||
        (cp >= 0x2e80 && cp <= 0xa4cf) || (cp >= 0xac00 && cp <= 0xd7a3) ||
        (cp >= 0xf900 && cp <= 0xfaff) || (cp >= 0xfe10 && cp <= 0xfe6f) ||
        (cp >= 0xff01 && cp <= 0xff60) || (cp >= 0xffe0 && cp <= 0xffe6) ||
        (cp >= 0x1f300 && cp <= 0x1faff) || (cp >= 0x20000 && cp <= 0x3fffd)) return 2;
    return 1;
}
}
