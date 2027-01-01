#pragma once

#include <cstddef>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace keeb {
// The live queue and history replay share the same byte limit, including separators.
class MessageQueue {
public:
    bool empty() const { return messages_.empty(); }
    std::span<const std::string> items() const { return messages_; }

    void append(const std::string& text) {
        validate(text);
        const auto separator = empty() ? 0u : 2u;
        check_size(bytes_ + separator, text.size());
        messages_.push_back(text);
        bytes_ += separator + text.size();
    }

    void replace(std::size_t index, const std::string& text) {
        const auto retained = bytes_ - messages_.at(index).size();
        if (text.empty()) {
            messages_.erase(messages_.begin() + static_cast<std::ptrdiff_t>(index));
            bytes_ = empty() ? 0 : retained - 2;
            return;
        }
        validate(text);
        check_size(retained, text.size());
        messages_[index] = text;
        bytes_ = retained + text.size();
    }

    std::string joined() const {
        std::string result;
        result.reserve(bytes_);
        for (const auto& message : messages_) {
            if (!result.empty()) result += "\n\n";
            result += message;
        }
        return result;
    }

private:
    static void validate(const std::string& text) {
        const auto first = text.find_first_not_of(" \t\n\r");
        if (first == text.npos || text[first] == '/' || text[first] == '!')
            throw std::runtime_error("Enter chat text without a leading / or !, or clear the field to remove it.");
    }
    static void check_size(std::size_t retained, std::size_t added) {
        constexpr std::size_t limit = 1024 * 1024;
        if (retained > limit || added > limit - retained)
            throw std::runtime_error("Queued messages exceed 1 MiB. Draft unchanged.");
    }

    std::vector<std::string> messages_;
    std::size_t bytes_ = 0;
};
}
