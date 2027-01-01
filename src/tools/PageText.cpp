#include "tools/Html.hpp"
#include <algorithm>
#include <array>
#include <stdexcept>
#include <utility>
#include <vector>

namespace keeb::web::html {
namespace {
using Text = std::string_view;

std::string folded(Text text) {
    std::string result(text);
    for (char& c : result)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return result;
}

bool heading(Text name) {
    return name.size() == 2 && name[0] == 'h' && name[1] >= '1' && name[1] <= '6';
}

// Delay separators until there is actual text. Inline tags can split a single
// identifier, while indentation between block elements is only layout.
class Writer {
    std::string out_, prefix_, code_;
    unsigned lines_ = 0, cells_ = 0, separators_ = 0;
    bool space_ = false, pre_ = false, cell_ = false;

    void boundary(unsigned lines = 1) {
        if (cell_) space_ = true;
        else lines_ = std::max(lines_, lines);
    }

    void flush() {
        if (!out_.empty()) {
            if (lines_) out_.append(lines_, '\n');
            else if (space_ && !separators_ && out_.back() != ' ') out_ += ' ';
        }
        // Keep empty columns between values, but drop trailing layout cells.
        for (unsigned i = 0; i < separators_; ++i) out_ += " | ";
        separators_ = 0;
        out_ += prefix_;
        prefix_.clear();
        lines_ = 0;
        space_ = false;
    }

    void end_code() {
        pre_ = false;
        if (trim(code_).empty()) { code_.clear(); return; }
        // A closing code fence must have its own line, even in a table.
        cells_ = separators_ = 0;
        lines_ = cell_ ? 1 : 2;
        flush();
        const Text fence = code_.find("```") == code_.npos ? "```" : "~~~";
        out_ += fence;
        out_ += '\n';
        out_ += code_;
        if (!out_.ends_with('\n')) out_ += '\n';
        out_ += fence;
        code_.clear();
        lines_ = cell_ ? 1 : 2;
    }

public:
    void text(Text data) {
        std::string decoded;
        if (data.find('&') != data.npos) {
            decoded = plain(data, false);
            data = decoded;
        }
        if (pre_) {
            code_ += data;
            return;
        }
        while (!data.empty()) {
            const auto pos = data.find_first_not_of(whitespace);
            if (pos != 0) space_ = true;
            if (pos == data.npos) break;
            data.remove_prefix(pos);
            const auto end = data.find_first_of(whitespace);
            flush();
            out_ += data.substr(0, end);
            if (end == data.npos) break;
            data.remove_prefix(end);
        }
    }

    void tag(Text name, bool closing) {
        if (pre_) {
            if (name == "pre" && closing) end_code();
            else if (name == "br") code_ += '\n';
            return;
        }
        if (name == "pre" && !closing) pre_ = true;
        else if (heading(name)) {
            boundary(2);
            prefix_ = closing ? "" : std::string(name[1] - '0', '#') + " ";
        } else if (name == "li") {
            boundary();
            prefix_ = closing ? "" : "- ";
        } else if (name == "tr") {
            cell_ = false;
            cells_ = separators_ = 0;
            boundary();
        } else if (name == "td" || name == "th") {
            cell_ = !closing;
            if (!closing && cells_++) ++separators_;
        } else if (name == "p" || name == "table" || name == "ul" || name == "ol" ||
                   name == "section" || name == "article" || name == "blockquote") boundary(2);
        else if (name == "br" || name == "hr" || name == "div" || name == "dt" ||
                 name == "dd" || name == "main" || name == "figcaption") boundary();
    }

    std::string take() { return std::move(out_); }
};

bool ignored(Text name, Text tag, Text role, Text classes, Text id) {
    if (name == "head" || name == "nav" || name == "footer" || name == "template" ||
        name == "svg" || name == "canvas" || name == "noscript" || name == "button" ||
        name == "select" || name == "form" || (name == "aside" && role != "note")) return true;
    if (role == "navigation" || role == "banner" || role == "contentinfo" || role == "search" ||
        attribute(tag, "aria-hidden") == "true" || attribute(tag, "hidden").data() != nullptr ||
        (name == "a" && attribute(tag, "data-contenteditbtn").data() != nullptr)) return true;
    if (id == "sitesub" || id == "contentsub" || id.ends_with("-footer")) return true;
    const auto style = attribute(tag, "style");
    if (style.find("display:none") != style.npos || style.find("display: none") != style.npos ||
        style.find("visibility:hidden") != style.npos || style.find("visibility: hidden") != style.npos)
        return true;
    for (auto token : {"nav", "navbar", "navigation", "sidebar", "breadcrumb", "breadcrumbs",
                       "toc", "t-navbar", "headerlink", "cookie-banner", "relatedbox", "editsection",
                       "mw-editsection", "catlinks", "content-header-controls", "dropdown-panel", "roffit"})
        if (has_class(classes, token)) return true;
    return false;
}

bool standalone(Text name) {
    return name == "area" || name == "base" || name == "br" || name == "col" ||
           name == "embed" || name == "hr" || name == "img" || name == "input" ||
           name == "link" || name == "meta" || name == "param" || name == "source" ||
           name == "track" || name == "wbr";
}

std::size_t tag_end(Text source, std::size_t pos) {
    char quote = 0;
    for (; pos < source.size(); ++pos) {
        const char c = source[pos];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '\'' || c == '"') quote = c;
        else if (c == '>') return pos;
    }
    return source.npos;
}

// Script and style bodies can contain arbitrary '<' characters, including
// strings that look like article markup. Only a matching end tag matters.
std::size_t after_raw(Text source, Text name, std::size_t pos) {
    const auto end_tag = "</" + std::string(name);
    while ((pos = source.find(end_tag, pos)) != source.npos) {
        pos += end_tag.size();
        if (pos < source.size() && (source[pos] == '>' || whitespace.find(source[pos]) != Text::npos)) {
            const auto end = source.find('>', pos);
            return end == source.npos ? source.size() : end + 1;
        }
    }
    return source.size();
}

struct Frame {
    Text name;
    unsigned region;
    bool hidden;
};
}

bool looks_like_html(Text prefix) {
    if (prefix.starts_with("\xef\xbb\xbf")) prefix.remove_prefix(3);
    prefix = trim(prefix);
    while (prefix.starts_with("<!--")) {
        const auto end = prefix.find("-->");
        if (end == prefix.npos) return false;
        prefix = trim(prefix.substr(end + 3));
    }
    const auto start = folded(prefix.substr(0, 32));
    if (start.starts_with("<!doctype html")) return true;
    if (start.empty() || start.front() != '<') return false;
    const auto end = start.find_first_of(" \t\r\n\f/>");
    if (end == start.npos) return false;
    const auto name = Text(start).substr(1, end - 1);
    return name == "html" || name == "head" || name == "body" || name == "main" ||
           name == "article" || name == "title" || name == "div" || name == "p" || heading(name);
}

std::string readable(Text source, std::stop_token stop) {
    // Fold a separate copy for matching. All displayed text comes from source.
    const auto lower = folded(source);
    const Text tags = lower;
    std::array<Writer, 3> regions;
    std::vector<Frame> stack{{{}, 0, false}};
    auto close = [&](Text name) {
        auto index = stack.size();
        while (index > 1 && stack[index - 1].name != name) --index;
        if (index == 1) return;
        while (stack.size() >= index) {
            auto frame = stack.back();
            if (!frame.hidden) regions[frame.region].tag(frame.name, true);
            stack.pop_back();
        }
    };

    for (std::size_t pos = 0; pos < tags.size();) {
        if (stop.stop_requested()) throw std::runtime_error("Cancelled");
        const auto parent = stack.back();
        if (tags[pos] != '<') {
            const auto end = std::min(source.find('<', pos), source.size());
            if (!parent.hidden) regions[parent.region].text(source.substr(pos, end - pos));
            pos = end;
            continue;
        }
        if (tags.substr(pos).starts_with("<!--")) {
            const auto end = tags.find("-->", pos + 4);
            if (end == tags.npos) break;
            pos = end + 3;
            continue;
        }
        const bool closing = tags.substr(pos).starts_with("</");
        const auto start = pos + (closing ? 2 : 1);
        if (start == tags.size() || ((tags[start] < 'a' || tags[start] > 'z') &&
                                    tags[start] != '!' && tags[start] != '?')) {
            if (!parent.hidden) regions[parent.region].text("<");
            ++pos;
            continue;
        }
        const auto end = tag_end(tags, start);
        if (end == tags.npos) break;
        pos = end + 1;
        const auto tag = trim(tags.substr(start, end - start));
        const auto name = tag.substr(0, tag.find_first_of(" \t\r\n\f/"));
        if (name.starts_with('!') || name.starts_with('?')) continue;
        if (closing) { close(name); continue; }
        if (name == "script" || name == "style" || name == "iframe" || name == "title") {
            if (!tag.ends_with('/')) pos = after_raw(tags, name, pos);
            continue;
        }
        if (name == "body") close("head");
        auto frame = stack.back();
        frame.name = name;
        if (!frame.hidden) {
            const auto classes = attribute(tag, "class");
            const auto role = attribute(tag, "role");
            const auto id = attribute(tag, "id");
            frame.hidden = ignored(name, tag, role, classes, id);
            if (name == "main" || role == "main" || name == "article" || id == "main") frame.region = 2;
            else if (!frame.region && (id == "content" || has_class(classes, "main")))
                frame.region = 1;
        }
        if (!frame.hidden) regions[frame.region].tag(name, false);
        if (!standalone(name) && !tag.ends_with('/')) {
            if (stack.size() >= 256) return {};
            stack.push_back(frame);
        }
    }
    // Close incomplete blocks on tolerant HTML input, including a final pre.
    while (stack.size() > 1) close(stack.back().name);
    for (auto it = regions.rbegin(); it != regions.rend(); ++it) {
        auto result = it->take();
        if (!trim(result).empty()) return result;
    }
    return {};
}
}
