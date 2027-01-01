#include "remote/Remote.hpp"
#include "app/Commands.hpp"
#include "remote/Page.hpp"
#include <chrono>
#include <cstdlib>

namespace keeb {
void Remote::toggle(Controller& app) {
    if (enabled()) {
        listener_.reset();
        closing_ = false;
        return app.local_status("Remote off. Connections closed.");
    }
    if (!std::getenv("KEEBCODE_REMOTE"))
        return app.local_status("Remote unavailable. Launch keebcode.ps1 --remote to publish port 8081.");
    try {
        listener_ = std::make_unique<RemoteListener>();
        instance_ = std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
        invalidate(true);
        app.local_status("Remote on port 8081. Open http://<this-PC-LAN-IP>:8081/remote. "
            "Anyone with access has full control. /remote to disconnect.");
    } catch (const std::exception& e) {
        listener_.reset();
        app.local_status(std::string("Remote unavailable. ") + e.what());
    }
}

void Remote::invalidate(bool reset) {
    ++revision_;
    if (reset) ++generation_;
}

std::string Remote::ticket() const {
    return instance_ + "-" + std::to_string(revision_);
}

void Remote::sync(const Controller& app, const Suggestions& menu) {
    std::string next = app.settings().selected + "/" + app.mode_name() + "/" + app.settings().current().thinking;
    next += app.busy() ? "/busy" : "/idle";
    if (!app.queue().empty()) next += "/queue/" + std::to_string(app.queue().size());
    if (app.queue_edit()) next += "/editing";
    if (!app.approvals_enabled()) next += "/auto";
    if (app.web_active()) next += "/web";
    if (auto row = app.approval_row()) next += "/approval/" + std::to_string(*row);
    if (app.reviewing()) next += "/review/" + std::to_string(app.request_number());
    for (const auto& skill : app.staged()) next += "/skill/" + skill.name;
    if (app.inspecting()) next += "/inspect";
    if (const auto& b = app.browser()) {
        next += "/history/" + std::to_string(b->selected);
        if (b->view) next += "/open/" + std::to_string(b->request);
        if (!b->body.empty()) next += "/body";
    }
    if (menu.picking()) next += menu.picking_skill() ? "/skills" : "/models";
    if (view_ != next) {
        view_ = std::move(next);
        invalidate();
    }
}

namespace {
Json denied(const char* reason) { return {{"error", reason}}; }
}

Json Remote::action(const Json& req, Controller& app, Suggestions& menu, bool editing, Change& change) {
    if (!req.contains("ticket") || req.at("ticket").string() != ticket())
        return denied("Session changed. Check the current view before trying again.");
    const auto& op = req.at("op").string();
    if (op == "off") {
        closing_ = true;
        return {{"off",true}};
    }
    const bool approval_setting = op == "send" && approval_command(req.at("text").string());
    if (editing && op != "cancel" && !approval_setting) return denied("Finish the draft in the terminal first.");
    if (approval_setting) {
        app.send(req.at("text").string());
    } else if (op == "cancel") {
        if (!app.busy()) return denied("Nothing is running.");
        app.cancel();
    } else if (app.approval_row()) {
        if (op != "approve" && op != "deny") return denied("Review the shell command first.");
        const auto reason = req.contains("reason") ? req.at("reason").string() : std::string{};
        if (reason.find('\0') != reason.npos || reason.find('\033') != reason.npos ||
            (op == "approve" && !reason.empty())) return denied("Invalid denial reason.");
        if (!app.decide_shell(op == "approve", reason)) {
            change.draw = true;
            return denied("Denial reason exceeds tool space. Shorten it and retry.");
        }
    } else if (app.reviewing()) {
        if (app.busy()) return denied("Wait for the summary or cancel it.");
        if (op == "back") app.discard_summary();
        else if (op == "accept" && app.summary_ready()) app.accept_summary();
        else if (op == "retry") {
            const auto text = req.contains("text") ? req.at("text").string() : std::string{};
            if (text.find('\0') != text.npos || text.find('\033') != text.npos) return denied("Invalid text.");
            if (!app.retry_summary(text)) return denied("Cannot retry. Check the compaction screen.");
        } else return denied("Review the summary first.");
    } else if (app.browser()) {
        using Browse = Controller::Browse;
        const auto& b = *app.browser();
        if (op == "back") app.browse(Browse::Back);
        else if (op == "inspect" && b.view) app.browse(Browse::Inspect);
        else if (op == "resume" && b.view && b.body.empty()) app.browse(Browse::Resume);
        else if (op == "open" && !b.view) {
            int index = req.at("index").integer();
            if (index < 0 || std::size_t(index) >= b.items.size()) return denied("Invalid selection.");
            app.browse(Browse::Open, index - b.selected);
        } else if (op == "next" || op == "previous") app.browse(Browse::Move, op == "next" ? 1 : -1);
        else return denied("Close history first.");
        change.clear = true;
    } else if (app.inspecting()) {
        if (op != "back" && op != "inspect") return denied("Close the inspector first.");
        app.inspect();
    } else if (menu.picking()) {
        if (op == "pick") {
            int index = req.at("index").integer();
            if (index < 0 || std::size_t(index) >= menu.items().size()) return denied("Invalid selection.");
            const auto& key = menu.items()[index].command;
            if (menu.picking_skill()) app.toggle_skill(key);
            else app.select_model(key);
        } else if (op != "back") return denied("Select an item or close the menu.");
        menu.close();
    } else if (op == "mode" || op == "effort") {
        if (!app.can_switch_model()) return denied("Finish the current operation first.");
        if (op == "mode") app.cycle_mode();
        else app.cycle();
    } else if (op == "inspect") app.inspect();
    else if (op == "send") {
        const auto& text = req.at("text").string();
        if (text.find('\0') != text.npos || text.find('\033') != text.npos) return denied("Invalid text.");
        if (text == "/remote") {
            closing_ = true;
            return {{"off",true}};
        }
        if (quits(text)) change.quit = true;
        else if (text == "/skill" || text == "/models") {
            if (!app.can_switch_model()) return denied("Finish the current operation first.");
            if (text == "/models") menu.show_models(app.settings());
            else {
                auto names = app.skill_names();
                if (names.empty()) return denied("No unused skills.");
                menu.show_skills(names, app.staged());
            }
        } else {
            change.draw = true;
            if (!app.send(text)) return denied("Not submitted. Check the session before retrying.");
            change.clear = text == "/new" || app.browser().has_value();
        }
    } else return denied("Unknown control.");
    invalidate(change.clear);
    change.draw = true;
    return {{"ok",true},{"quit",change.quit}};
}

Remote::Change Remote::pump(Controller& app, Suggestions& menu, bool editing) {
    Change change;
    if (!enabled()) return change;
    listener_->pump([&](bool page_request, std::string_view body) -> std::string {
        if (closing_ || change.quit) return R"({"off":true})";
        if (page_request) return body == "html" ? page::html : page::script;
        Json req = Json::parse(body);
        sync(app, menu);
        if (req.at("op").string() == "poll") return snapshot(req, app, menu).dump();
        return action(req, app, menu, editing, change).dump();
    });
    if (closing_) {
        toggle(app);
        change.draw = true;
    }
    return change;
}
}
