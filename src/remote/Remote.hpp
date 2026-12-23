#pragma once
#include "app/Controller.hpp"
#include "host/RemoteListener.hpp"
#include "ui/Suggestions.hpp"
#include <memory>

namespace keeb {
// One frontend for the existing controller. No second session or tool runner.
class Remote {
public:
    struct Change {
        bool draw = false, clear = false, quit = false;
    };
    bool enabled() const { return listener_ != nullptr; }
    void toggle(Controller& app);
    void invalidate(bool reset = false);
    Change pump(Controller& app, Suggestions& menu, bool editing);

private:
    std::unique_ptr<RemoteListener> listener_;
    std::string instance_, view_;
    std::uint64_t generation_ = 0, revision_ = 0;
    bool closing_ = false;
    void sync(const Controller& app, const Suggestions& menu);
    std::string ticket() const;
    Json snapshot(const Json& request, const Controller& app, const Suggestions& menu) const;
    Json action(const Json& request, Controller& app, Suggestions& menu, bool editing, Change& change);
};
}
