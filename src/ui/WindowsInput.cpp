#include "ui/WindowsInput.hpp"
#include "ui/Editor.hpp"
#include "data/Utf8.hpp"
#include <charconv>
#include <cstdint>
#include <utility>

namespace keeb {
namespace {
// CSI virtual-key ; scan-code ; UTF-16 ; key-down ; modifiers ; repeat _
struct Record {
    std::uint16_t key{}, scan{}, character{}, down{}, modifiers{}, repeat{1};
};

bool parse(std::string_view packet, Record& record) {
    packet.remove_prefix(2);
    for (auto* field : {&record.key, &record.scan, &record.character,
                        &record.down, &record.modifiers, &record.repeat}) {
        const auto sep = field == &record.repeat ? '_' : ';';
        const auto end = packet.find(sep);
        if (end == packet.npos) return false;
        if (end) {
            const auto limit = packet.data() + end;
            auto [next, error] = std::from_chars(packet.data(), limit, *field);
            if (error != std::errc{} || next != limit) return false;
        }
        packet.remove_prefix(end + 1);
    }
    return packet.empty() && record.down == 1;
}

std::string translate(Record record, char32_t& high) {
    const bool shift = record.modifiers & 0x10;
    const bool ctrl = (record.modifiers & 0x0c) && !(record.modifiers & 0x03);
    switch (record.key) {
        case 0x08: return "\177";
        case 0x09: return shift ? "\033[Z" : "\t";
        case 0x0d: return shift ? "\033[13;2u" : "\r";
        case 0x1b: return "\033[27u";
        case 0x21: return "\033[5~";
        case 0x22: return "\033[6~";
        case 0x23: return "\033[F";
        case 0x24: return "\033[H";
        case 0x25: return "\033[D";
        case 0x26: return "\033[A";
        case 0x27: return "\033[C";
        case 0x28: return "\033[B";
        case 0x2e: return "\033[3~";
        case 0x71: return "\033OQ";
    }
    if (ctrl && record.key >= 'A' && record.key <= 'Z')
        return std::string(1, static_cast<char>(record.key - 'A' + 1));
    const char32_t cp = record.character;
    if (!cp) return {};
    if (cp >= 0xd800 && cp <= 0xdbff) {
        high = cp;
        return {};
    }
    const auto lead = std::exchange(high, 0);
    if (cp >= 0xdc00 && cp <= 0xdfff)
        return lead ? utf8(0x10000 + ((lead - 0xd800) << 10) + cp - 0xdc00) : utf8(0xfffd);
    return utf8(cp);
}
}

void WindowsInput::append(std::string_view bytes, std::string& output) {
    pending_ += bytes;
    std::string_view remaining(pending_);
    while (!remaining.empty()) {
        const auto event = next_key(remaining, bytes.empty());
        if (event.empty()) break;
        if (event.starts_with("\033[") && event.ends_with('_')) {
            Record record;
            if (parse(event, record)) {
                const auto key = translate(record, high_);
                for (unsigned i = 0; i < record.repeat && !key.empty(); ++i) output += key;
            }
        } else output += event;
        remaining.remove_prefix(event.size());
    }
    pending_.erase(0, pending_.size() - remaining.size());
}
}
