#pragma once

#include <functional>
#include <string>
#include <string_view>

namespace keeb {
class Sse {
public:
    using Listener = std::function<void(std::string_view)>;
    explicit Sse(const Listener& listener) : listener_(listener) {}
    void feed(std::string_view bytes);
    void finish();

private:
    Listener listener_;
    std::string line_, data_;
    bool after_cr_ = false;
    void line();
};
}
