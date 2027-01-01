#pragma once

#include <string>
#include <string_view>

namespace keeb {
struct Command {
    std::string_view name;
    std::string_view description;
};

inline constexpr Command commands[] = {
    {"/help",    "Show commands and shortcuts"},
    {"/remote",  "Toggle phone control on a --remote launch"},
    {"/models",  "Choose a model profile"},
    {"/skill",   "Attach a Markdown skill to the next prompt"},
    {"/approve", "Toggle shell approval anytime or set on/off"},
    {"/web",     "Toggle configured web tools (on by default)"},
    {"/zword",   "Toggle Zword MCP tools for this session"},
    {"/inspect", "View the latest request  F2"},
    {"/context", "Show conversation and token usage"},
    {"/pin",     "Pin a correction after the task  /pin TEXT"},
    {"/compact", "Generate and review a conversation summary"},
    {"/reload",  "Reload settings and profiles"},
    {"/new",     "Start a session and reload SYSTEM.md and AGENTS.md"},
    {"/history", "Browse and resume project sessions"},
    {"/mark",    "Add a local annotation  /mark TEXT"},
    {"/exit",    "Quit KeebCode"},
    {"/quit",    "Quit KeebCode"},
};

inline bool quits(std::string_view command) {
    return command == "/exit" || command == "/quit";
}

inline bool approval_command(std::string_view line) {
    return line == "/approve" || line == "/approve on" || line == "/approve off";
}

inline std::string command_help() {
    std::string help;
    for (auto [name, description] : commands)
        help += std::string(name) + "    " + std::string(description) + "\n";
    return help + "!COMMAND runs locally without model context\n"
                  "Shell review    Y approve or N deny with optional reason    Enter confirm\n"
                  "Tab cycles thinking   Shift+Tab switches Execute / Plan\n"
                  "Enter queues during a turn   Esc cancels the turn\n"
                  "Up on the first prompt line edits the queue   Enter saves   Esc discards edits\n"
                  "Clear a queued message and press Enter to remove it\n"
                  "F2 inspects   Ctrl+A selects the draft\n"
                  "Drag to select   Ctrl+C or right-click copies   Ctrl+V pastes\n"
                  "Up/Down move in draft   Wheel / PgUp / PgDn scroll   End follows";
}
}
