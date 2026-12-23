#include "host/RemoteListener.hpp"
#include "remote/Protocol.hpp"
#include <winsock2.h>
#include <ws2tcpip.h>
#include <algorithm>
#include <chrono>
#include <stdexcept>
#include <utility>
#include <vector>

namespace keeb {
namespace {
struct Sockets {
    Sockets() {
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data)) throw std::runtime_error("Initialize remote sockets failed");
    }
    ~Sockets() { WSACleanup(); }
};
void initialize() { static Sockets sockets; (void)sockets; }

class Socket {
public:
    explicit Socket(SOCKET value = INVALID_SOCKET) : value_(value) {}
    ~Socket() { if (value_ != INVALID_SOCKET) closesocket(value_); }
    Socket(const Socket&) = delete;
    Socket& operator=(const Socket&) = delete;
    Socket(Socket&& other) noexcept : value_(std::exchange(other.value_, INVALID_SOCKET)) {}
    Socket& operator=(Socket&& other) noexcept {
        if (this != &other) {
            if (value_ != INVALID_SOCKET) closesocket(value_);
            value_ = std::exchange(other.value_, INVALID_SOCKET);
        }
        return *this;
    }
    SOCKET get() const { return value_; }
private:
    SOCKET value_;
};

void nonblocking(SOCKET socket) {
    u_long enabled = 1;
    if (ioctlsocket(socket, FIONBIO, &enabled)) throw std::runtime_error("Set remote socket nonblocking failed");
}
}

struct RemoteListener::State {
    using Clock = std::chrono::steady_clock;
    struct Peer {
        Socket socket;
        Clock::time_point deadline;
        std::string input, output;
        std::size_t sent = 0;
    };
    Socket listener;
    std::vector<Peer> peers;

    State() : listener(::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)) {
        if (listener.get() == INVALID_SOCKET) throw std::runtime_error("Create remote socket failed");
        nonblocking(listener.get());
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_port = htons(8081);
        address.sin_addr.s_addr = htonl(INADDR_ANY);
        if (bind(listener.get(), reinterpret_cast<sockaddr*>(&address), sizeof address) ||
            listen(listener.get(), 8)) throw std::runtime_error("Listen on port 8081 failed");
    }

    bool advance(Peer& peer, const Handler& respond) {
        if (Clock::now() >= peer.deadline) return false;
        if (peer.output.empty()) {
            char buffer[32768];
            int count = recv(peer.socket.get(), buffer, sizeof buffer, 0);
            if (count == SOCKET_ERROR) {
                auto error = WSAGetLastError();
                return error == WSAEWOULDBLOCK || error == WSAEINTR;
            }
            if (!count) return false;
            peer.input.append(buffer, count);
            try { peer.output = remote_reply(peer.input, respond); }
            catch (const std::exception&) { peer.output = remote_rejection(); }
            if (peer.output.empty()) return true;
            peer.input.clear();
        }
        int count = send(peer.socket.get(), peer.output.data() + peer.sent,
                         static_cast<int>(peer.output.size() - peer.sent), 0);
        if (count == SOCKET_ERROR) {
            auto error = WSAGetLastError();
            return error == WSAEWOULDBLOCK || error == WSAEINTR;
        }
        peer.sent += count;
        return count > 0 && peer.sent < peer.output.size();
    }

    void pump(const Handler& respond) {
        while (peers.size() < 8) {
            auto client = accept(listener.get(), nullptr, nullptr);
            if (client == INVALID_SOCKET) break;
            Socket socket(client);
            nonblocking(socket.get());
            peers.push_back({std::move(socket), Clock::now() + std::chrono::seconds(8), {}, {}});
        }
        std::erase_if(peers, [&](Peer& peer) { return !advance(peer, respond); });
    }
};

RemoteListener::RemoteListener() {
    initialize();
    state_ = std::make_unique<State>();
}
RemoteListener::~RemoteListener() = default;
void RemoteListener::pump(const Handler& respond) { state_->pump(respond); }
}
