#pragma once

#include "stream/Bytes.h"

#include <string>
#include <vector>

namespace kumori {

struct Peer {
    std::uint32_t ip = 0; // as it goes on the wire
    std::uint16_t port = 0;
    static Peer of(const std::string& address, std::uint16_t port);
    bool valid() const { return ip && port; }
};

// A plain IPv4 socket for one stream. Sending is safe from any thread.
class Udp {
public:
    Udp() = default;
    ~Udp();
    Udp(const Udp&) = delete;
    Udp& operator=(const Udp&) = delete;

    bool open(int receiveBuffer);
    std::uint16_t port() const { return m_port; }
    // Whether the network took it.
    bool send(View data, const Peer& to) const;
    // Lets what is sent get no further than this many routers, and hears of it when one of them turns
    // it back. 0 takes both away again. Linux only.
    void limitHops(int hops) const;
    std::intptr_t handle() const { return m_handle; }
    // Waits up to `ms` for something to read.
    bool wait(int ms) const;
    // The same for several, and which of them have something.
    static std::vector<bool> wait(std::span<const Udp* const> any, int ms);
    // What the system lets this socket hold, and how many datagrams it has thrown away for want of
    // room. -1 where it does not say.
    struct Room {
        int bytes = -1, dropped = -1;
    };
    Room room() const;
    // How long the datagram that was read last had been here by then, in milliseconds. Linux only.
    double layMs() const;
    // One datagram, or nothing when none is waiting. The view is into `buffer`.
    std::span<std::uint8_t> read(std::span<std::uint8_t> buffer, Peer* from = nullptr) const;

private:
    std::intptr_t m_handle = -1;
    std::uint16_t m_port = 0;
};

} // namespace kumori
