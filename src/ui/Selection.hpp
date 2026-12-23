#pragma once

#include "ui/Layout.hpp"
#include <span>

namespace keeb {
class Selection {
public:
    void press(Cell cell) { anchor_ = focus_ = cell; dragging_ = true; }
    void extend(Cell cell) { if (dragging_) focus_ = cell; }
    void release() { dragging_ = false; }
    void clear() { *this = {}; }
    bool active() const { return anchor_ != focus_; }
    std::string render(const TextRow& row, int index, bool whole = false) const;
    std::string text(std::span<const TextRow> rows) const;

private:
    std::string_view slice(std::string_view text, int row) const;
    Cell anchor_, focus_;
    bool dragging_ = false;
};
}
