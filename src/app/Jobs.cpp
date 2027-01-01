#include "app/Controller.hpp"
#include <algorithm>
#include <utility>

namespace keeb {
namespace {
std::string duration(int seconds) {
    return std::to_string(seconds / 60) + (seconds % 60 < 10 ? ":0" : ":") +
           std::to_string(seconds % 60);
}
}

std::string Controller::activity_status(int width) const {
    std::string line;
    if (approval_row()) return {};
    if (execution_ && execution_->call.name == "shell") {
        line = duration(elapsed_ms(tool_started_) / 1000);
        if (auto timeout = execution_->display.timeout; timeout && *timeout > 0)
            line += " / " + duration(*timeout);
        if (int(line.size()) + 10 <= width) line = "Shell  " + line;
    } else if (execution_ && execution_->call.name == "search") {
        const auto& scan = execution_->search;
        line = "Search  " + duration(elapsed_ms(tool_started_) / 1000) + "  ";
        if (!scan.total) line += "Counting files  " + std::to_string(scan.files);
        else {
            line += std::to_string(scan.files) + "/" + std::to_string(scan.total) + " files";
            const auto bytes = "  " + std::to_string(scan.bytes / (1024 * 1024)) + " MiB read";
            if (int(line.size() + bytes.size()) <= width) line += bytes;
        }
    }
    if (!jobs_.empty()) {
        auto count = std::to_string(jobs_.size());
        if (line.empty()) {
            line = "Background " + count;
            for (const auto& job : jobs_) {
                auto detail = "    PID " + std::to_string(job.process.background_pid()) + "  " +
                              duration(elapsed_ms(job.started) / 1000);
                if (int(line.size() + detail.size()) > width) break;
                line += detail;
            }
        }
        else if (int(line.size() + count.size()) + 16 <= width) line += "    Background " + count;
        else line += "  +" + count;
    }
    if (execution_ && !execution_->display.preview.empty())
        line += "    " + execution_->display.preview;
    return line;
}

void Controller::job_notice(const Job& job, std::string text, Kind kind) {
    auto label = "Background PID " + std::to_string(job.process.background_pid()) + "  " + text;
    // Local jobs and jobs from another session never enter the active journal.
    if (!job.log.empty() && job.log == journal_.path()) notice(std::move(label), kind);
    else session_.notice(std::move(label), kind);
}

bool Controller::update_jobs() {
    int seconds = -1;
    if (execution_ && (execution_->call.name == "shell" || execution_->call.name == "search") && !approval_row())
        seconds = elapsed_ms(tool_started_) / 1000;
    else if (!jobs_.empty()) seconds = elapsed_ms(jobs_.front().started) / 1000;
    bool dirty = std::exchange(displayed_seconds_, seconds) != seconds;
    std::erase_if(jobs_, [&](Job& job) {
        std::string output;
        try {
            const auto result = job.process.poll_background(output);
            if (!output.empty()) {
                job_notice(job, "output");
                if (!job.log.empty() && job.log == journal_.path())
                    journal_.stream(Kind::Output, output);
                session_.append(Kind::Output, output);
                dirty = true;
            }
            if (!result) return false;
            job_notice(job, "exit=" + std::to_string(*result) + " after " +
                duration(elapsed_ms(job.started) / 1000), *result ? Kind::Error : Kind::Info);
        } catch (const std::exception& error) {
            job_notice(job, error.what(), Kind::Error);
        }
        dirty = true;
        return true;
    });
    return dirty;
}

void Controller::stop_jobs() {
    for (const auto& job : jobs_) job_notice(job, "stopping on exit");
    jobs_.clear();
}
}
