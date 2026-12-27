#include "stream/nvst/PortRace.h"

#include "core/Thread.h"

#include <algorithm>
#include <chrono>
#include <ranges>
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

static constexpr int Runners = 12;
// The routers close to the player are the same for every port, and too far out a packet could arrive.
static constexpr int NearestHop = 4, FarthestHop = 12;
// For the answers of one round. The handshake leaves about a quarter of a second for them all.
static constexpr auto Round = 75ms;
// Far routers answer only a dozen or so at once, so after the first round only the best are asked.
static constexpr std::size_t Finalists = 4;
static constexpr int Rounds = 4;
// Less than this is chance, and more so where a single answer has to do.
static constexpr double WorthIt = 2, WorthItOnce = 4;

static double middle(std::vector<double> v)
{
    if (v.empty()) return -1;
    std::ranges::nth_element(v, v.begin() + std::ptrdiff_t(v.size() / 2));
    return v[v.size() / 2];
}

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
        if (socket->open(8 << 20)) m_runners.push_back({std::move(socket), {}});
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
    m_told = QByteArray::number(m_runners.size()) + " ports, at hop " + QByteArray::number(m_hops) + ", ms and answers:";
    std::size_t best = 0;
    double least = -1;
    std::vector<double> all;
    for (std::size_t i = 0; i < m_runners.size(); ++i) {
        const double ms = middle(m_runners[i].ms);
        m_told += ' ' + QByteArray::number(ms, 'f', 1) + '/' + QByteArray::number(m_runners[i].ms.size());
        if (ms < 0) continue;
        all.push_back(ms);
        // One that has proven itself goes before one that answered once.
        const bool proven = m_runners[i].ms.size() > 1, before = least >= 0 && m_runners[best].ms.size() > 1;
        if (least < 0 || (proven == before ? ms < least : proven)) best = i, least = ms;
    }
    // A first one that went unanswered is taken to be like most.
    const double first = m_runners[0].ms.empty() ? middle(all) : middle(m_runners[0].ms);
    if (least < 0 || first - least < (m_runners[best].ms.size() > 1 ? WorthIt : WorthItOnce)) best = 0;
    m_told += " | took number " + QByteArray::number(best + 1);
    auto chosen = std::move(m_runners[best].socket);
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
        std::vector<double>* ms;
        Clock::time_point sent{};
        bool waiting = false;
    };
    // Every lane sends one packet, a little after the one before it, and has until the end of the
    // round to hear of it.
    const auto race = [this](std::vector<Lane> lanes) {
        std::vector<pollfd> fds;
        for (const auto& l : lanes) {
            l.socket->limitHops(l.hops);
            fds.push_back({int(l.socket->handle()), 0, 0});
        }
        const auto began = Clock::now();
        for (std::size_t sent = 0, heard = 0; !m_quit && heard < lanes.size() && Clock::now() - began < Round;) {
            for (; sent < lanes.size() && Clock::now() - began >= sent * 700us; ++sent) {
                auto& l = lanes[sent];
                l.waiting = true;
                l.sent = Clock::now();
                l.socket->send(Nothing, m_rig);
            }
            ::poll(fds.data(), fds.size(), 1);
            const auto now = Clock::now();
            for (std::size_t i = 0; i < lanes.size(); ++i) {
                if (!fds[i].revents || !turnedBack(fds[i].fd) || !std::exchange(lanes[i].waiting, false)) continue;
                lanes[i].ms->push_back(std::chrono::duration<double, std::milli>(now - lanes[i].sent).count());
                ++heard;
            }
        }
    };

    // The farthest router that answers sees the most of the way.
    std::vector<Udp> scouts(FarthestHop - NearestHop + 1);
    std::vector<std::vector<double>> found(scouts.size());
    std::vector<Lane> lanes;
    for (std::size_t i = 0; i < scouts.size(); ++i) if (scouts[i].open(1 << 18)) lanes.push_back({&scouts[i], NearestHop + int(i), &found[i]});
    race(std::move(lanes));

    const auto answered = [this] { return std::size_t(std::ranges::count_if(m_runners, [](const Runner& r) { return !r.ms.empty(); })); };
    for (int i = int(found.size()) - 1; i >= 0 && !m_quit && answered() < m_runners.size() / 2; --i) {
        if (found[std::size_t(i)].empty()) continue;
        m_hops = NearestHop + i;
        lanes.clear();
        for (auto& r : m_runners) {
            r.ms.clear();
            lanes.push_back({r.socket.get(), m_hops, &r.ms});
        }
        race(std::move(lanes));
    }
    for (int round = 1; round < Rounds && !m_quit; ++round) {
        std::vector<Runner*> best;
        for (auto& r : m_runners) if (!r.ms.empty()) best.push_back(&r);
        std::ranges::sort(best, {}, [](const Runner* r) { return middle(r->ms); });
        lanes.clear();
        for (auto* r : best | std::views::take(Finalists)) lanes.push_back({r->socket.get(), m_hops, &r->ms});
        race(std::move(lanes));
    }
}

#else

void PortRace::run() {}

#endif

} // namespace kumori
