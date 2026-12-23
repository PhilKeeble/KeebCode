#include "app/Controller.hpp"

namespace keeb {
void Controller::toggle_zword() {
    if (zword_) {
        zword_.reset();
        turn_mcp_definitions_.clear();
        reset_measurements();
        record_state(true);
        notice("Zword MCP disabled for this session. Model shell available if configured.");
        return;
    }
    connecting_zword_ = true;
    busy_ = true;
    notice("Starting Zword MCP...");
    worker_ = std::jthread([this](std::stop_token stop) {
        Update update{Kind::Info, {}, true};
        try {
            const auto workspace = std::filesystem::current_path();
            const auto store = (workspace / ".zword").string();
            update.connected_mcp = std::make_unique<mcp::Client>("zword",
                std::vector<std::string>{"zword-mcp", "--tools", "compact", "--store", store,
                                         "--import-root", workspace.string()}, stop);
        } catch (const std::exception& e) { update.text = e.what(); }
        post(std::move(update));
    });
}
}
