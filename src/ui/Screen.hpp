#pragma once
#include "host/Console.hpp"
#include "ui/Layout.hpp"
#include "ui/Scrollbar.hpp"
#include <optional>

namespace keeb {
// The transcript starts below the two fixed header rows. Its height changes
// when a menu opens, independently of the physical terminal dimensions.
class Screen {
public:
    using Lines = std::vector<std::string>;
    void present(Lines frame, Size size, Scrollbar bar, std::optional<Cell> cursor);
    const Scrollbar& scrollbar() const { return bar_; }
    int scrollbar_column() const { return size_.width - 1; }
    void spin(int height, std::string_view spinner);

private:
    Lines previous_;
    Scrollbar bar_;
    Size size_{};
};
}
