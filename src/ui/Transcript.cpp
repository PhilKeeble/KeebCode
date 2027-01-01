#include "ui/Transcript.hpp"
#include "ui/DiffView.hpp"
#include "ui/Palette.hpp"

namespace keeb {
void append_info(Rows& rows, std::string_view text, int width) {
    append_rows(rows, text, width, palette::muted);
    rows.emplace_back();
}

void Transcript::extend(Tail& tail, std::string_view text, int width, const char* style, Band band) {
    tail.length = text.size();
    auto layout = wrap(text.substr(tail.offset), width);
    layout.rows.front().continued = tail.continued;
    rows_.resize(tail.row);
    tail.row += layout.resume_row;
    tail.offset += layout.resume_byte;
    tail.continued = layout.rows[layout.resume_row].continued;
    for (auto& row : layout.rows) {
        row.style = style;
        row.band = band;
        rows_.push_back(std::move(row));
    }
}

void Transcript::stream(const Entry& entry, int width) {
    using namespace palette;
    const bool output = entry.kind == Kind::Output;
    const bool thought = entry.kind == Kind::Thinking;
    if (!tail_) {
        if (thought) rows_.push_back({"Thinking", thinking});
        else if (!output) rows_.push_back({"Assistant", lavender});
        tail_ = Tail{rows_.size()};
    }
    std::string_view text = entry.text;
    // The following entry already starts on a fresh row.
    if (output && text.ends_with('\n')) text.remove_suffix(1);
    extend(*tail_, text, width, output ? running.body : thought ? thinking : ink,
           output ? Band::Body : Band::None);
    tail_->length = entry.text.size();
    if (!output) rows_.emplace_back();
}

void Transcript::append(const Entry& entry, int width) {
    using namespace palette;
    auto style = ink;
    switch (entry.kind) {
        case Kind::User: rows_.push_back({"You", rose}); break;
        case Kind::Steering: rows_.push_back({"You  /  Steering", rose}); break;
        case Kind::SentFromQueue: append_rows(rows_, "You  /  Sent from queue", width, rose); break;
        case Kind::Thinking:
        case Kind::Answer:
        case Kind::Output: return stream(entry, width);
        case Kind::Mark: style = mark; rows_.push_back({"Mark", mark}); break;
        case Kind::Info: return append_info(rows_, entry.text, width);
        case Kind::Error: style = red; break;
        case Kind::Action:
            tool_start_ = rows_.size();
            append_rows(rows_, entry.text, width, running.heading, Band::Heading);
            return;
        case Kind::Diff: return append_diff(rows_, entry.text, width);
        case Kind::Success:
        case Kind::Failure: {
            const auto& colors = entry.kind == Kind::Success ? success : failure;
            if (tool_start_) {
                // Update cached rows once, without wrapping the output again.
                for (auto i = *tool_start_; i < rows_.size(); ++i) {
                    auto& row = rows_[i];
                    if (row.band == Band::Heading) row.style = colors.heading;
                    if (row.band == Band::Body) row.style = colors.body;
                }
                tool_start_.reset();
            }
            append_rows(rows_, entry.text, width, colors.heading, Band::Heading);
            rows_.emplace_back();
            return;
        }
    }
    append_rows(rows_, entry.text, width, style);
    rows_.emplace_back();
}

// Each call grows independently. Rebuild later previews only if an earlier
// one changes its layout. Never commit preview rows to the transcript.
void Transcript::prepare(std::span<const ToolPreview> previews, int width) {
    std::size_t first = cached_rows_;
    std::size_t index = 0;
    for (std::size_t slot = 0; slot < previews.size(); ++slot) {
        const auto& preview = previews[slot];
        if (preview.name.empty() && !preview.bytes) continue;
        auto heading = wrap("Preparing  " + preview.name + "  " + std::to_string(preview.bytes) + " bytes", width);
        const auto body = first + heading.rows.size();
        if (index < preparing_.size()) {
            const auto& cached = preparing_[index];
            if (cached.slot != slot || cached.body != body || cached.tail.length > preview.text.size())
                preparing_.resize(index);
        }
        if (index == preparing_.size()) preparing_.push_back({slot, body, body, Tail{body}});
        if (rows_.size() < body) rows_.resize(body);
        for (auto& line : heading.rows) {
            line.style = palette::running.heading;
            line.band = Band::Heading;
            rows_[first++] = std::move(line);
        }
        if (preparing_[index].tail.length != preview.text.size()) {
            preparing_.resize(index + 1);
            extend(preparing_[index].tail, preview.text, width, palette::running.body, Band::Body);
            preparing_[index].end = rows_.size();
        }
        first = preparing_[index++].end;
    }
    rows_.resize(first);
    preparing_.resize(index);
}

void Transcript::update(std::span<const Entry> entries, int width, std::span<const ToolPreview> previews) {
    if (entries.size() == cached_entries_ + (tail_ ? 1 : 0) &&
        (!tail_ || tail_->length == entries.back().text.size()))
        return prepare(previews, width);
    preparing_.clear();
    rows_.resize(cached_rows_);
    while (cached_entries_ < entries.size()) {
        const auto& entry = entries[cached_entries_];
        append(entry, width);
        cached_rows_ = rows_.size();
        // Only the tail of a stream can still receive deltas.
        if (tail_ && cached_entries_ + 1 == entries.size()) break;
        tail_.reset();
        ++cached_entries_;
    }
    prepare(previews, width);
}
}
