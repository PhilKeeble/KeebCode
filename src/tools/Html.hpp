#pragma once
#include <stop_token>
#include <string>
#include <string_view>

namespace keeb::web::html {
inline constexpr std::string_view whitespace = " \t\r\n\f";

std::string_view trim(std::string_view text);
// An absent attribute returns a default view. An empty quoted value still
// points into the tag, which matters for boolean attributes such as hidden.
std::string_view attribute(std::string_view tag, std::string_view name);
bool has_class(std::string_view classes, std::string_view name);
std::string plain(std::string_view text, bool strip_tags = true);

bool looks_like_html(std::string_view prefix);
std::string readable(std::string_view source, std::stop_token stop = {});
}
