#pragma once
#include <memory>
#include <string>
#include <string_view>

namespace keeb {
struct Size {
    int width, height;
    bool operator==(const Size&) const = default;
};

// Write one rendered UTF-8 terminal frame using the platform console API.
void terminal_write(std::string_view utf8);

class Console {
public:
    Console();
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;
    Size size() const;
    std::string read(int timeout_ms);
    void copy(std::string_view text) const;
    bool closed() const;
    bool windows_input() const;

private:
    struct State;
    std::unique_ptr<State> state_;
};
}
