#pragma once

#include "core/Session.hpp"
#include "ui/Layout.hpp"
#include <optional>

namespace keeb {
void append_info(Rows& rows, std::string_view text, int width);

class Transcript {
public:
    void update(std::span<const Entry> entries, int width, std::span<const ToolPreview> previews = {});
    const Rows& rows() const { return rows_; }
    std::optional<std::size_t> tool_start() const { return tool_start_; }

private:
    struct Tail {
        std::size_t row, offset = 0, length = std::string::npos;
        bool continued = false;
    };
    void extend(Tail& tail, std::string_view text, int width, const char* style, Band band);
    void stream(const Entry& entry, int width);
    void prepare(std::span<const ToolPreview> previews, int width);
    void append(const Entry& entry, int width);
    Rows rows_;
    std::size_t cached_entries_ = 0, cached_rows_ = 0;
    std::optional<Tail> tail_;
    struct Preview {
        std::size_t slot, body, end;
        Tail tail;
    };
    std::vector<Preview> preparing_;
    std::optional<std::size_t> tool_start_;
};
}
