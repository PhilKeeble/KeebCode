#include "app/Probe.hpp"
#include "host/Paths.hpp"
#include "ui/Terminal.hpp"
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <utility>

int main(int argc, char** argv) try {
    std::string_view mode = argc == 2 ? argv[1] : "";
    if (argc > 2 || (argc == 2 && mode != "--probe" && mode != "--smoke" && mode != "--version")) {
        std::cerr << "Usage: keebcode [--probe | --smoke | --version]\n";
        return 2;
    }
    if (mode == "--version") {
        std::cout << "KeebCode " KEEBCODE_VERSION "\n";
        return 0;
    }
    auto directory = keeb::app_directory();
    auto settings = keeb::load_settings(directory / "config");
    if (mode.empty()) keeb::run_terminal(directory, std::move(settings));
    else keeb::probe(settings.current(), mode == "--smoke");
    return 0;
} catch (const std::exception& error) {
    std::cerr << "KeebCode: " << error.what() << '\n';
    return 1;
}
