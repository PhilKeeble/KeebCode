#include "host/RemoteListener.hpp"
#include "platform/linux/Descriptor.hpp"
#include "remote/Protocol.hpp"
#include <algorithm>
#include <arpa/inet.h>
#include <chrono>
#include <sys/socket.h>
#include <vector>

namespace keeb {
struct RemoteListener::State {
    using Clock = std::chrono::steady_clock;
    struct Peer {
        Descriptor socket;
        Clock::time_point deadline;
        std::string input, output;
        std::size_t sent = 0;
    };
    Descriptor listener;
    std::vector<Peer> peers;

    State() : listener(::socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0)) {
        int yes = 1;
        if (setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &yes, sizeof yes))
            system_failure("Set remote socket options");
        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_port = htons(8081);
        if (bind(listener.get(), reinterpret_cast<sockaddr*>(&addr), sizeof addr) ||
            listen(listener.get(), 8)) system_failure("Listen on port 8081");
    }

    bool advance(Peer& peer, const Handler& respond) {
        if (Clock::now() >= peer.deadline) return false;
        if (peer.output.empty()) {
            char part[32768];
            auto count = recv(peer.socket.get(), part, sizeof part, 0);
            if (count < 0) return errno == EAGAIN || errno == EINTR;
            if (!count) return false;
            peer.input.append(part, static_cast<std::size_t>(count));
            try { peer.output = remote_reply(peer.input, respond); }
            catch (const std::exception&) { peer.output = remote_rejection(); }
            if (peer.output.empty()) return true;
            peer.input.clear();
        }
        auto count = send(peer.socket.get(), peer.output.data() + peer.sent,
                          peer.output.size() - peer.sent, MSG_NOSIGNAL);
        if (count < 0) return errno == EAGAIN || errno == EINTR;
        peer.sent += static_cast<std::size_t>(count);
        return count > 0 && peer.sent < peer.output.size();
    }

    void pump(const Handler& respond) {
        while (peers.size() < 8) {
            int fd = accept4(listener.get(), nullptr, nullptr, SOCK_NONBLOCK | SOCK_CLOEXEC);
            if (fd < 0) break;
            peers.push_back({Descriptor(fd), Clock::now() + std::chrono::seconds(8), {}, {}});
        }
        std::erase_if(peers, [&](Peer& peer) { return !advance(peer, respond); });
    }
};

RemoteListener::RemoteListener() : state_(std::make_unique<State>()) {}
RemoteListener::~RemoteListener() = default;
void RemoteListener::pump(const Handler& respond) { state_->pump(respond); }
}
