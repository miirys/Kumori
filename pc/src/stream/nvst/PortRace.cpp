#include "stream/nvst/PortRace.h"

#include "core/Thread.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <ranges>
#include <tuple>
#include <utility>

#ifdef __linux__
#include <linux/errqueue.h>
#include <netinet/in.h>
#include <netinet/ip_icmp.h>
#include <poll.h>
#include <sys/socket.h>
#endif

namespace kumori {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// About one port in six is fast.
static constexpr int Runners = 24;
// The routers close to the player are the same for every port, and too far out a packet could arrive.
static constexpr int NearestHop = 4, FarthestHop = 12;
// For the answers of one round. The handshake leaves about a fifth of a second for them all, so what
// takes this many milliseconds longer than the fastest is not waited for.
static constexpr auto Round = 75ms, Look = 50ms;
static constexpr double Hopeless = 4;
// Whoever is this close to the best at the near router is timed at the far one.
static constexpr double Close = 1.5;
// Far routers answer only a few at once.
static constexpr std::size_t Few = 4;

[[maybe_unused]] static double since(Clock::time_point from, Clock::time_point now) { return std::chrono::duration<double, std::milli>(now - from).count(); }

PortRace::~PortRace()
{
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
}

void PortRace::start(const Peer& rig)
{
    m_rig = rig;
    const auto add = [this] {
        auto socket = std::make_unique<Udp>();
        if (socket->open(8 << 20)) m_runners.push_back({std::move(socket)});
    };
    add();
#ifdef __linux__
    if (m_runners.empty() || !rig.valid() || (ntohl(rig.ip) >> 24) == 127) return;
    while (m_runners.size() < Runners) {
        const auto before = m_runners.size();
        add();
        if (m_runners.size() == before) break;
    }
    m_thread = std::thread([this] { run(); });
#endif
}

std::unique_ptr<Udp> PortRace::take()
{
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
    if (m_runners.empty()) return nullptr;
    const auto best = std::ranges::min_element(m_runners, {}, [](const Runner& r) { return std::tuple(r.atFar < 0, r.atFar, r.atNear < 0, r.atNear); });
    const auto told = [](double ms) { return ms < 0 ? QByteArray("-") : QByteArray::number(ms, 'f', 1); };
    m_told = QByteArray::number(m_runners.size()) + " ports, ms to hop " + QByteArray::number(m_near) + " and " + QByteArray::number(m_far) + ':';
    for (const auto& r : m_runners) m_told += ' ' + told(r.atNear) + (r.atFar < 0 ? QByteArray() : '/' + told(r.atFar));
    m_told += " | took number " + QByteArray::number(best - m_runners.begin() + 1) + " by " + (best->atFar >= 0 ? "hop " + QByteArray::number(m_far) : best->atNear >= 0 ? "hop " + QByteArray::number(m_near) : QByteArray("chance")) + ", " + told(best->atNear) + " and " + told(best->atFar);
    auto chosen = std::move(best->socket);
    m_runners.clear();
    chosen->limitHops(0);
    return chosen;
}

#ifdef __linux__

// Whether a router said that a packet of this socket had used up its hops.
static bool turnedBack(int handle)
{
    bool any = false;
    while (true) {
        std::uint8_t data[64];
        alignas(cmsghdr) char about[256];
        iovec part{data, sizeof data};
        msghdr m{};
        m.msg_iov = &part;
        m.msg_iovlen = 1;
        m.msg_control = about;
        m.msg_controllen = sizeof about;
        if (::recvmsg(handle, &m, MSG_ERRQUEUE | MSG_DONTWAIT) < 0) return any;
        for (auto* c = CMSG_FIRSTHDR(&m); c; c = CMSG_NXTHDR(&m, c)) {
            if (c->cmsg_level != IPPROTO_IP || c->cmsg_type != IP_RECVERR) continue;
            const auto* e = reinterpret_cast<const sock_extended_err*>(CMSG_DATA(c));
            any |= e->ee_origin == SO_EE_ORIGIN_ICMP && e->ee_type == ICMP_TIME_EXCEEDED;
        }
    }
}

void PortRace::run()
{
    nameStreamThread("kumori-ports");
    static constexpr std::uint8_t Nothing[] = {0x7f}; // no protocol of a rig begins like this
    struct Lane {
        const Udp* socket;
        int hops;
        double* ms;
        Clock::time_point sent{};
        bool waiting = false;
    };
    struct Pace {
        std::size_t group;
        Clock::duration between, longest;
        bool all = false;  // waits for the slow ones too
        double enough = 0; // one as fast as this ends it
    };
    // Every lane sends one packet, a little after the one before it and in groups, and has until the
    // end of the round to hear of it, or until it can no longer be among the fast ones.
    const auto race = [this](std::vector<Lane> lanes, const Pace& pace) {
        std::vector<pollfd> fds;
        for (const auto& l : lanes) {
            l.socket->limitHops(l.hops);
            fds.push_back({int(l.socket->handle()), 0, 0});
        }
        const auto began = Clock::now();
        const auto due = [&](std::size_t i) { return began + i * 500us + i / pace.group * pace.between; };
        double least = 1e9;
        for (std::size_t sent = 0, heard = 0; !m_quit && heard < lanes.size() && least > pace.enough && Clock::now() < due(lanes.size() - 1) + pace.longest;) {
            if (!pace.all && sent == lanes.size() && std::ranges::none_of(lanes, [&, now = Clock::now()](const Lane& l) { return l.waiting && since(l.sent, now) < least + Hopeless; })) break;
            for (; sent < lanes.size() && Clock::now() >= due(sent); ++sent) {
                auto& l = lanes[sent];
                l.waiting = true;
                l.sent = Clock::now();
                l.socket->send(Nothing, m_rig);
            }
            ::poll(fds.data(), fds.size(), 1);
            const auto now = Clock::now();
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                if (!fds[i].revents || !turnedBack(fds[i].fd) || !std::exchange(lanes[i].waiting, false)) continue;
                const double ms = since(lanes[i].sent, now);
                *lanes[i].ms = ms;
                least = std::min(least, ms);
                ++heard;
            }
        }
    };

    // Which routers answer, the farthest first. Those far out get a second chance. For the rig of the
    // last race it is known.
    static std::mutex lock;
    static std::pair<std::uint32_t, std::vector<int>> last;
    std::vector<int> hops;
    {
        std::scoped_lock hold(lock);
        if (last.first == m_rig.ip) hops = last.second;
    }
    std::vector<Udp> scouts(2 * (FarthestHop - NearestHop + 1));
    if (hops.empty()) {
        std::vector<double> found(scouts.size(), -1);
        std::vector<Lane> lanes;
        const auto hopOf = [&](std::size_t i) { return FarthestHop - int(i % (scouts.size() / 2)); };
        for (std::size_t i = 0; i < scouts.size(); ++i) if ((i < scouts.size() / 2 || hopOf(i) > 7) && scouts[i].open(1 << 18)) lanes.push_back({&scouts[i], hopOf(i), &found[i]});
        race(std::move(lanes), {scouts.size() / 2, 6ms, Look, true});
        for (std::size_t i = 0; i < scouts.size() / 2; ++i) if (found[i] >= 0 || found[i + scouts.size() / 2] >= 0) hops.push_back(hopOf(i));
        if (m_quit) return;
    }
    if (hops.empty()) return;

    // The near one is two routers closer, where that one answers, or else the next that does.
    const auto answered = [this] { return std::size_t(std::ranges::count_if(m_runners, [](const Runner& r) { return r.atNear >= 0; })); };
    for (const int hop : hops) {
        if (hop > hops.front() - 2 && hops.back() <= hops.front() - 2) continue;
        m_near = hop;
        std::vector<Lane> lanes;
        for (auto& r : m_runners) {
            r.atNear = -1;
            lanes.push_back({r.socket.get(), hop, &r.atNear});
        }
        race(std::move(lanes), {lanes.size(), 0ms, Round});
        if (m_quit) return;
        if (answered() >= m_runners.size() / 2) break;
    }
    if (!answered()) return;
    {
        std::scoped_lock hold(lock);
        last = {m_rig.ip, hops};
    }

    std::vector<Runner*> close;
    for (auto& r : m_runners) if (r.atNear >= 0) close.push_back(&r);
    std::ranges::sort(close, {}, &Runner::atNear);
    const double least = close.front()->atNear;
    std::erase_if(close, [least](const Runner* r) { return r->atNear > least + Close; });
    for (const int hop : hops) {
        if (hop <= m_near || m_quit) break;
        m_far = hop;
        // Whoever is not heard from is asked once more.
        for (int time = 0; time < 2 && !m_quit && std::ranges::none_of(close, [least](const Runner* r) { return r->atFar >= 0 && r->atFar <= least + 0.5; }); ++time) {
            std::vector<Lane> lanes;
            for (auto* r : close) if (r->atFar < 0) lanes.push_back({r->socket.get(), hop, &r->atFar});
            if (!lanes.empty()) race(std::move(lanes), {Few, 10ms, Round, false, least + 0.5}); // no way is shorter than to the near one
        }
        if (std::ranges::any_of(close, [](const Runner* r) { return r->atFar >= 0; })) break;
    }
}

#else

void PortRace::run() {}

#endif

} // namespace kumori
