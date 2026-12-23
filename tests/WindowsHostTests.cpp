#include "host/Files.hpp"
#include "host/LogFile.hpp"
#include "host/Process.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <stop_token>
#include <thread>

namespace {
void check(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}
struct Cleanup {
    std::filesystem::path path;
    ~Cleanup() { std::error_code error; std::filesystem::remove_all(path, error); }
};
}

int main(int argc, char** argv) try {
    using namespace keeb;
    namespace fs = std::filesystem;
    check(argc == 2, "Pass a build directory");
    const auto root = fs::path(argv[1]) / "windows-host-fixture";
    fs::create_directories(root);
    Cleanup cleanup{root};
    auto file = root / "nested" / "sample.txt";
    publish(file, {}, "first\n");
    auto first = version(file);
    check(first && read_bytes(file, *first, 0, 6) == "first\n", "Create/read Windows file");
    publish(file, first, "second\n");
    auto second = version(file);
    check(second && read_bytes(file, *second, 0, 7) == "second\n", "Replace Windows file");
    try { publish(file, first, "stale\n"); throw std::runtime_error("Stale edit accepted"); }
    catch (const std::runtime_error& error) {
        check(std::string_view(error.what()) != "Stale edit accepted", "Reject stale edit");
    }

    auto log = root / "test.jsonl";
    {
        LogFile writer(log, std::nullopt);
        writer.append("complete\npartial");
        try { LogFile other(log, std::uintmax_t(16)); throw std::runtime_error("Second writer accepted"); }
        catch (const std::exception& error) {
            check(std::string_view(error.what()) != "Second writer accepted", "Exclusive history writer");
        }
        auto saved = writer.preserve_tail(log, 16, "partial");
        check(fs::exists(saved), "Preserve incomplete history tail");
        writer.append("continued\n");
    }
    {
        std::ifstream input(log, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(input)), {});
        check(content == "complete\ncontinued\n", "Resume history in original file");
    }

    ShellProcess shell;
    std::string output;
    auto receive = [&](std::string_view text) { output += text; };
    check(shell.run("Write-Output 'visible'", {}, {}, receive) == 0 &&
          output.find("visible") != output.npos, "PowerShell output");
    output.clear();
    check(shell.run("pwd", {}, {}, receive) == 0 &&
          output.find("CLIXML") == output.npos &&
          output.find(fs::current_path().filename().string()) != output.npos,
          "PowerShell location without progress markup");
    output.clear();
    check(shell.run("exit 7", {}, {}, receive) == 7, "PowerShell exit status");
    std::stop_source cancel;
    std::jthread stopper([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(150));
        cancel.request_stop();
    });
    try {
        shell.run("Start-Sleep -Seconds 10", {}, cancel.get_token(), receive);
        throw std::runtime_error("Cancelled shell survived");
    } catch (const std::exception& error) {
        check(std::string_view(error.what()) == "Cancelled", "Cancel PowerShell process");
    }
    std::cout << "Windows host checks passed\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
