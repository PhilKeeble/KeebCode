#pragma once
#include <string_view>

namespace keeb {
// A pipe read can split an ANSI sequence at any byte. Keep only the
// parser state between reads, including the handoff to a background job.
class ShellOutput {
public:
    std::string_view plain_text(char* buffer, std::size_t size) {
        std::size_t written = 0;
        for (std::size_t i = 0; i < size; ++i) {
            const char c = buffer[i];
            if (c == '\x1b') {
                state_ = State::Escape;
                continue;
            }
            if (state_ == State::Escape && c == '[') {
                state_ = State::Csi;
                continue;
            }
            if (state_ == State::Csi) {
                if (c >= ' ' && c <= '?') continue; // Parameters and intermediates
                state_ = State::Text;
                if (c >= '@' && c <= '~') continue; // Final byte, e.g. m or K
            }
            // A malformed sequence must not swallow a newline or UTF-8 text.
            state_ = State::Text;
            buffer[written++] = c;
        }
        return {buffer, written};
    }

private:
    enum class State { Text, Escape, Csi };
    State state_ = State::Text;
};
}
