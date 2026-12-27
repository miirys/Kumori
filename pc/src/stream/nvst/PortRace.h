#pragma once

#include "stream/nvst/Udp.h"

#include <QByteArray>

#include <atomic>
#include <memory>
#include <thread>
#include <vector>

namespace kumori {

// A provider with several paths side by side picks one by the addresses and ports of a stream, and
// they can differ by many milliseconds. This opens a few sockets, times each one's path towards the
// rig, and keeps the best. Its packets have a limited number of hops: they end at a router on the way
// and never reach the rig, so the rig cannot take one of them for the stream's own.
// Linux only. Other systems keep a router's answer to themselves, and then the first socket stays.
class PortRace {
public:
    ~PortRace();
    // Opens the sockets and begins. Until `take` it goes on by itself.
    void start(const Peer& rig);
    // Ends it. The first socket, unless another one was clearly faster. Null when none would open.
    std::unique_ptr<Udp> take();
    const Peer& rig() const { return m_rig; }
    // For the log: numbers only.
    QByteArray told() const { return m_told; }

private:
    struct Runner {
        std::unique_ptr<Udp> socket;
        std::vector<double> ms;
    };
    void run();
    Peer m_rig;
    std::vector<Runner> m_runners;
    int m_hops = 0;
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
    QByteArray m_told;
};

} // namespace kumori
