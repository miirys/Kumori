#pragma once

#include "stream/nvst/Udp.h"

#include <QByteArray>

#include <atomic>
#include <chrono>
#include <memory>
#include <thread>
#include <vector>

namespace kumori {

// A provider with several paths side by side picks one by the addresses and ports of a stream, and
// they can differ by many milliseconds. This opens a few sockets, times each one's path towards the
// rig, and keeps the best. A router that answers readily sorts out the slow ones; the ways can part once
// more behind it, so the rest are timed at the farthest one that answers at all. Its packets have a limited number of hops: they end at a router on the way
// and never reach the rig, so the rig cannot take one of them for the stream's own.
// What it times is the way out, and each router's own way back. The way back from the rig is chosen
// far out there by the stream's own addresses and ports, and nothing sent from here tells which one
// that will be before the rig itself has answered on the socket.
// Linux only. Other systems keep a router's answer to themselves, and then the first socket stays.
class PortRace {
public:
    ~PortRace();
    // Opens the sockets and begins. Until `take` it goes on by itself.
    void start(const Peer& rig);
    // Ends it. The fastest at the far router, or at the near one if none was heard from there, or else
    // the first. Null when none would open.
    std::unique_ptr<Udp> take(std::size_t more = 0);
    // Up to so many of the others that `take` was asked for, with their numbers: most of them the next
    // best, and a few of the slowest, which are there to tell whether these times foretell anything.
    struct Other {
        int number;
        std::unique_ptr<Udp> socket;
    };
    std::vector<Other> others() { return std::move(m_others); }
    int taken() const { return m_taken; }
    const Peer& rig() const { return m_rig; }
    // For the log: numbers only.
    QByteArray told() const { return m_told; }

private:
    struct Runner {
        std::unique_ptr<Udp> socket;
        double atNear = -1, atFar = -1; // milliseconds to either router and back, or -1 without an answer
        std::uint8_t count = 0;         // the last packet's number
        std::chrono::steady_clock::time_point asked{}; // when the last one left that no answer came to,
        int hops = 0;                                  // and for which router
    };
    void run();
    Peer m_rig;
    std::vector<Runner> m_runners;
    std::vector<Other> m_others;
    int m_taken = 0;
    int m_near = 0, m_far = 0; // how many hops away the routers are
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
    QByteArray m_told;
};

} // namespace kumori
