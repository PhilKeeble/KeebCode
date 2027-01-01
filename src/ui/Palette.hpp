#pragma once

namespace keeb::palette {
inline constexpr auto background = "\033[0;48;2;0;0;0m";
inline constexpr auto lavender = "\033[1;38;2;188;145;255m";
inline constexpr auto rose = "\033[1;38;2;255;140;186m";
inline constexpr auto queued = "\033[1;38;2;241;196;117m";
inline constexpr auto ink = "\033[22;38;2;242;239;244m";
inline constexpr auto muted = "\033[38;2;161;159;168m";
inline constexpr auto thinking = "\033[3;38;2;177;149;197m";
inline constexpr auto red = "\033[38;2;255;126;110m";
inline constexpr auto dim = "\033[38;2;88;62;105m";
inline constexpr auto mark = "\033[1;38;2;250;195;91m";
inline constexpr auto highlight = "\033[38;2;27;12;32;48;2;246;169;218m";

struct ToolColors {
    const char* heading;
    const char* body;
};
inline constexpr ToolColors running{
    "\033[1;38;2;222;195;255;48;2;54;34;69m",
    "\033[22;38;2;232;222;241;48;2;32;22;42m"};
inline constexpr ToolColors success{
    "\033[1;38;2;153;236;185;48;2;18;55;37m",
    "\033[22;38;2;222;236;230;48;2;14;31;26m"};
inline constexpr ToolColors failure{
    "\033[1;38;2;255;167;162;48;2;79;24;36m",
    "\033[22;38;2;255;224;228;48;2;47;18;27m"};
inline constexpr auto added = "\033[38;2;167;239;191;48;2;16;46;32m";
inline constexpr auto removed = "\033[38;2;255;176;173;48;2;66;23;32m";
inline constexpr auto file = "\033[1;38;2;224;201;252;48;2;43;30;56m";
inline constexpr auto context = "\033[22;38;2;184;177;193;48;2;26;22;32m";
inline constexpr auto plus = "\033[38;2;149;235;176m";
inline constexpr auto minus = "\033[38;2;255;153;158m";
}
