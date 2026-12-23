#pragma once

#include "ui/Layout.hpp"

namespace keeb {
void append_diff(Rows& rows, std::string_view patch, int width);
std::string diff_gutter(const TextRow& row);
std::string diff_summary(const std::string& text);
}
