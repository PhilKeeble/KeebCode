#pragma once

#include <string>
#include <string_view>

namespace keeb {
// Decode Win32 input records from the Windows terminal, before ordinary
// key parsing. Mouse events and bracketed paste can arrive on the same stream.
class WindowsInput {
public:
    void append(std::string_view bytes, std::string& output);
    bool pending() const { return !pending_.empty(); }
private:
    std::string pending_;
    char32_t high_ = 0;
};
}
