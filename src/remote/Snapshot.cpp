#include "remote/Remote.hpp"
#include "app/Commands.hpp"
#include <algorithm>

namespace keeb {
namespace {
const char* label(Kind k) {
    switch (k) {
        case Kind::User: return "You";
        case Kind::Steering: return "Steering";
        case Kind::Queued: return "Queued";
        case Kind::Thinking: return "Thinking";
        case Kind::Answer: return "Assistant";
        case Kind::Info: return "Info";
        case Kind::Error: return "Error";
        case Kind::Action: return "Tool";
        case Kind::Output: return "Output";
        case Kind::Success: return "Success";
        case Kind::Failure: return "Failure";
        case Kind::Diff: return "Diff";
        case Kind::Mark: return "Mark";
    }
    return "Info";
}

// Keep a byte position within the latest row because the active stream appends to it.
struct Cursor {
    int row = 0, offset = 0;
    std::size_t space = 128 * 1024;
    Json::Array chunks;
    bool more = false;

    void append(const char* kind, std::string_view text) {
        if (offset < 0 || std::size_t(offset) > text.size()) throw std::runtime_error("Invalid cursor");
        if (!text.empty() && std::size_t(offset) < text.size() && (text[offset] & 0xc0) == 0x80)
            throw std::runtime_error("Invalid UTF-8 cursor");
        text.remove_prefix(offset);
        auto n = std::min(space, text.size());
        while (n && n < text.size() && (text[n] & 0xc0) == 0x80) --n;
        if (n || !offset)
            chunks.push_back({{"kind",kind},{"append",offset != 0},{"text",std::string(text.substr(0,n))}});
        offset += int(n);
        space -= n;
        more = n < text.size();
    }
};
}

Json Remote::snapshot(const Json& req, const Controller& app, const Suggestions& menu) const {
    const auto& b = app.browser();
    const bool inspect = b ? !b->body.empty() : app.inspecting();
    const auto& profile = app.settings().current();
    const auto approval = app.approval_row();
    std::string screen = approval ? "approval" : app.reviewing() ? "compact" : inspect ? "inspect" : b ? (b->view ? "session" : "history") :
                         menu.picking() ? "picker" : "chat";
    std::string epoch = instance_ + "-" + std::to_string(generation_);
    if (b) epoch += "/history/" + std::to_string(b->selected) + (b->view ? "/open" : "");
    if (inspect) epoch += "/inspect/" + (b ? std::to_string(b->request) : std::to_string(revision_));
    const auto stream = std::to_string(app.request_number());
    if (app.reviewing()) epoch += "/compact/" + stream;
    if (inspect && !b) epoch += "/" + stream;
    bool reset = !req.contains("epoch") || req.at("epoch").string() != epoch;
    Cursor cur;
    if (!reset) {
        cur.row = req.at("row").integer();
        cur.offset = req.at("offset").integer();
        if (cur.row < 0) throw std::runtime_error("Invalid cursor");
    }
    Json::Array items, staged, previews;
    auto history = app.transcript().size();
    auto count = inspect ? (b || app.staged().empty() ? 1u : app.staged().size()) :
                 (b && !b->view ? 0u : history);
    if (std::size_t(cur.row) >= count && count) throw std::runtime_error("Invalid row");
    while (std::size_t(cur.row) < count) {
        if (!inspect) {
            const auto& entry = app.transcript()[cur.row];
            cur.append(label(entry.kind), entry.text);
        } else if (b) cur.append("Request", b->body);
        else if (!app.staged().empty()) cur.append("Skill", app.staged()[cur.row].text);
        else if (!app.request().empty()) cur.append("Request", app.request());
        else if (!app.instructions().empty()) cur.append("Instructions", app.instructions());
        else cur.append("Info", "No request yet.");
        if (cur.more || std::size_t(cur.row + 1) == count) break;
        ++cur.row;
        cur.offset = 0;
        if (cur.chunks.size() >= 256 || cur.space < 4) { cur.more = true; break; }
    }
    if (b && !b->view) {
        for (const auto& entry : b->items) items.emplace_back(entry.label);
    } else if (menu.picking()) {
        for (const auto& entry : menu.items()) items.emplace_back(entry.command + "   " + entry.description);
    }
    for (const auto& skill : app.staged()) staged.emplace_back(skill.name);
    // Tool arguments can grow for minutes. Only send the new bytes of each preview.
    bool repeat = !reset && req.contains("stream") && req.at("stream").string() == stream;
    if (!inspect && !b && !cur.more) {
        for (const auto& preview : app.previews()) {
            const auto index = previews.size();
            Cursor part;
            part.space = cur.space;
            if (repeat && req.contains("positions") && index < req.at("positions").array().size())
                part.offset = req.at("positions").array()[index].integer();
            const auto start = part.offset;
            part.append("Tool", preview.text);
            previews.push_back({{"label","Preparing " + preview.name + "  " + std::to_string(preview.bytes) + " bytes"},
                                {"offset",part.offset},{"append",start != 0},
                                {"text",part.chunks.empty() ? "" : part.chunks.front().at("text").string()}});
            cur.space = part.space;
            if (part.more || cur.space < 4) { cur.more = true; break; }
        }
    }
    std::string status = approval ? "Approve shell?" : app.loop_detected() ? "Loop Detected" : app.compacting() ? "Compacting" :
                         app.queued_count() ? "Message queued" : app.executing() ? "Running" :
                         app.preparing_tool() ? "Preparing" : app.busy() ? "Streaming" :
                         app.reviewing() ? "Review summary" : "Ready";
    if (!app.approvals_enabled()) status += " · Shell auto";
    Json result{{"ticket",ticket()},{"epoch",epoch},{"reset",reset},
                {"row",cur.row},{"offset",cur.offset},{"more",cur.more},{"changes",std::move(cur.chunks)},
                {"view",screen},{"history",bool(b)},{"items",std::move(items)},{"staged",std::move(staged)},
                {"selection",b ? b->selected : menu.selected()},{"preview",std::move(previews)},{"stream",stream},
                {"mode",app.mode_name()},{"zword",app.zword_active()},
                {"model",profile.name},{"effort",profile.thinking},
                {"busy",app.busy()},{"status",status},{"usage",app.status(200)},
                {"message",b ? b->error : app.shell_status(160)}};
    if (app.reviewing()) result["canAccept"] = app.summary_ready();
    // Enable phone decisions only once the full action has reached the page.
    if (approval && (std::size_t(cur.row) > *approval ||
        (std::size_t(cur.row) == *approval && std::size_t(cur.offset) == app.transcript()[*approval].text.size())))
        result["approvalRow"] = static_cast<int>(*approval);
    if (b && b->view && b->request && b->error.empty()) {
        result["message"] = "Request " + std::to_string(b->request) + "/" +
            std::to_string(b->view->position.request) + "   " + b->view->details.at(b->request-1);
    }
    if (reset) {
        Json::Array names;
        for (const auto& command : commands) names.emplace_back(std::string(command.name));
        result["commands"] = std::move(names);
    }
    return result;
}
}
