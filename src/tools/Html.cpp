#include "tools/Html.hpp"
#include "data/Utf8.hpp"
#include <charconv>

namespace keeb::web::html {
using Text = std::string_view;

Text trim(Text text) {
    const auto start = text.find_first_not_of(whitespace);
    if (start == text.npos) return {};
    return text.substr(start, text.find_last_not_of(whitespace) - start + 1);
}

Text attribute(Text tag, Text name) {
    while (!tag.empty()) {
        const auto start = tag.find_first_not_of(whitespace);
        if (start == tag.npos) break;
        tag.remove_prefix(start);
        const auto end = tag.find_first_of("= \t\r\n\f");
        if (end == tag.npos) return tag == name ? tag : Text{};
        const auto key = tag.substr(0, end);
        tag.remove_prefix(end);
        const auto eq = tag.find_first_not_of(whitespace);
        if (eq == tag.npos || tag[eq] != '=') {
            if (key == name) return key; // Boolean attribute.
            continue;
        }
        const auto first = tag.find_first_not_of(whitespace, eq + 1);
        if (first == tag.npos) break;
        tag.remove_prefix(first);
        const bool quoted = tag.front() == '"' || tag.front() == '\'';
        const auto last = quoted ? tag.find(tag.front(), 1) : tag.find_first_of(whitespace);
        if (quoted && last == tag.npos) break;
        if (key == name) return quoted ? tag.substr(1, last - 1) : tag.substr(0, last);
        if (last == tag.npos) break;
        tag.remove_prefix(last + 1);
    }
    return {};
}

bool has_class(Text classes, Text name) {
    while (!classes.empty()) {
        const auto end = classes.find_first_of(whitespace);
        if (classes.substr(0, end) == name) return true;
        if (end == classes.npos) break;
        classes.remove_prefix(end + 1);
    }
    return false;
}

static std::string entity(Text code) {
    if (code == "amp") return "&";
    if (code == "lt") return "<";
    if (code == "gt") return ">";
    if (code == "quot") return "\"";
    if (code == "apos") return "'";
    if (code == "nbsp") return " ";
    if (code == "hellip") return "…";
    if (code == "ndash") return "–";
    if (code == "mdash") return "—";
    if (code == "lsquo") return "‘";
    if (code == "rsquo") return "’";
    if (code == "ldquo") return "“";
    if (code == "rdquo") return "”";
    if (code == "rarr") return "→";
    if (code == "copy") return "©";
    if (code == "middot") return "·";
    if (code == "ensp" || code == "emsp" || code == "thinsp") return " ";
    if (!code.starts_with('#')) return {};
    code.remove_prefix(1);
    const bool hex = code.starts_with('x') || code.starts_with('X');
    if (hex) code.remove_prefix(1);
    unsigned cp = 0;
    const auto [end, ec] = std::from_chars(code.data(), code.data() + code.size(), cp, hex ? 16 : 10);
    if (ec != std::errc{} || end != code.data() + code.size() || cp > 0x10ffff ||
        (cp < 32 && cp != '\n' && cp != '\t' && cp != '\r') || cp == 127 ||
        (cp >= 0xd800 && cp <= 0xdfff)) return {};
    return utf8(cp);
}

// Strip inline markup before decoding entities so literal &lt; and &gt; survive.
std::string plain(Text text, bool strip_tags) {
    std::string out;
    while (!text.empty()) {
        if (strip_tags && text.front() == '<') {
            const auto end = text.find('>');
            if (end == Text::npos) break;
            text.remove_prefix(end + 1);
            continue;
        }
        if (text.front() == '&') {
            const auto end = text.substr(0, 16).find(';');
            if (end != Text::npos) {
                const auto decoded = entity(text.substr(1, end - 1));
                if (!decoded.empty()) {
                    out += decoded;
                    text.remove_prefix(end + 1);
                    continue;
                }
            }
        }
        out += text.front();
        text.remove_prefix(1);
    }
    return out;
}

}
