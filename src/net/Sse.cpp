#include "net/Sse.hpp"
#include <stdexcept>

namespace keeb {
void Sse::feed(std::string_view bytes) {
    for (char c : bytes) {
        const bool skip = after_cr_ && c == '\n';
        after_cr_ = c == '\r';
        if (skip) continue;
        if (c == '\r' || c == '\n') line();
        else line_ += c;
        if (line_.size() + data_.size() > 4 * 1024 * 1024)
            throw std::runtime_error("Oversized SSE event");
    }
}

void Sse::line() {
    if (line_.empty()) {
        if (!data_.empty()) {
            data_.pop_back();
            listener_(data_);
            data_.clear();
        }
    } else if (line_ == "data" || line_.starts_with("data:")) {
        std::string_view value(line_);
        value.remove_prefix(line_ == "data" ? 4 : 5);
        if (value.starts_with(' ')) value.remove_prefix(1);
        data_.append(value);
        data_ += '\n';
    }
    line_.clear();
}

void Sse::finish() {
    if (!line_.empty()) line();
    line();
}
}
