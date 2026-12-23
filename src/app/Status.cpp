#include "app/Status.hpp"
#include <iomanip>
#include <sstream>

namespace keeb {
namespace {
std::string count(Count value) {
    return (value.estimated ? "~" : "") + std::to_string(value.tokens);
}
}

std::string token_status(const Totals& totals, int window, int width) {
    const auto sent = count(totals.sent);
    const auto received = count(totals.received);
    const auto context = count(totals.context) + "/" + std::to_string(window);
    auto percent = 100.0 * totals.context.tokens / window;
    std::ostringstream ratio;
    if (percent > 0 && percent < 0.1) ratio << "<0.1%";
    else ratio << std::fixed << std::setprecision(1) << percent << '%';
    std::string full = "Sent " + sent + "   Received " + received + "   Context " + context + " (" + ratio.str() + ")";
    if (static_cast<int>(full.size()) <= width) return full;
    auto compact = "In " + sent + "  Out " + received + "  Ctx " + context + " " + ratio.str();
    if (static_cast<int>(compact.size()) <= width) return compact;
    return "In " + sent + " Out " + received + " " + (totals.context.estimated ? "~" : "") + ratio.str();
}
}
