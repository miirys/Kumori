#pragma once

// A pretend internet between this process and a rig: routers in a row that use up a packet's hops and
// say so, and a provider that has several ways side by side and picks one by addresses and ports, as
// `PortRace` meets it. It is made of a network of the process's own and touches no real one. Linux
// only, and only where the system lets a process have one.

#include "stream/nvst/Udp.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <net/route.h>
#include <poll.h>
#include <sched.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

class Internet {
public:
    // A place where the ways part: behind which router, and how much longer each is than the shortest,
    // there and back in milliseconds.
    struct Fork {
        int after;
        std::vector<double> longer;
    };
    struct Plan {
        std::vector<double> hops{0.4, 2, 4, 5, 6, 7, 8, 9, 13, 14, 18, 22, 24}; // milliseconds to each router and back
        double rig = 25;                                                        // and to the rig
        std::vector<Fork> forks{{6, {0, 4, 5, 6, 6, 12}}, {9, {0, 3, 6}}};
        std::vector<double> back{0}; // the ways from the rig, picked by the same addresses and ports the other way round
        std::set<int> silent{1 + 6, 1 + 8, 1 + 10, 1 + 11, 1 + 12}; // routers that never answer
        std::map<int, int> atOnce{{10, 4}};                         // that answer this many at once, and one more every 10 ms
        double sway = 0;                                            // up to so many milliseconds on top of each packet
        int lost = 0;                                               // so many in a hundred, each way
        bool noUdp = false;                                         // nothing of it gets through to the rig
        std::uint32_t salt = 1;
    };
    static constexpr const char* Here = "10.200.0.2";

    // A network of its own for the calling thread and those it starts. False where that is not allowed.
    static bool apart()
    {
        if (::unshare(CLONE_NEWNET) == 0) return true;
        const auto uid = ::getuid();
        if (::unshare(CLONE_NEWUSER | CLONE_NEWNET) != 0) return false;
        const auto say = [](const char* file, const std::string& text) {
            const int f = ::open(file, O_WRONLY);
            const bool good = f >= 0 && ::write(f, text.data(), text.size()) == ssize_t(text.size());
            if (f >= 0) ::close(f);
            return good;
        };
        return say("/proc/self/uid_map", "0 " + std::to_string(uid) + " 1");
    }
    // A door out of the calling thread's network, or -1.
    static int door(const char* address)
    {
        const int f = ::open("/dev/net/tun", O_RDWR | O_NONBLOCK | O_CLOEXEC), s = ::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        ifreq r{};
        std::strcpy(r.ifr_name, "door");
        r.ifr_flags = IFF_TUN | IFF_NO_PI;
        bool good = f >= 0 && ::ioctl(f, TUNSETIFF, &r) == 0;
        auto& a = reinterpret_cast<sockaddr_in&>(r.ifr_addr);
        const auto put = [&](unsigned long what, const char* ip) {
            a = {};
            a.sin_family = AF_INET;
            ::inet_pton(AF_INET, ip, &a.sin_addr);
            good = good && ::ioctl(s, what, &r) == 0;
        };
        put(SIOCSIFADDR, address);
        put(SIOCSIFNETMASK, "255.255.255.0");
        for (const char* name : {"lo", "door"}) {
            std::strcpy(r.ifr_name, name);
            good = good && ::ioctl(s, SIOCGIFFLAGS, &r) == 0;
            r.ifr_flags |= IFF_UP;
            good = good && ::ioctl(s, SIOCSIFFLAGS, &r) == 0;
        }
        rtentry way{};
        way.rt_flags = RTF_UP;
        way.rt_dev = r.ifr_name;
        for (auto* to : {&way.rt_dst, &way.rt_genmask}) reinterpret_cast<sockaddr_in*>(to)->sin_family = AF_INET;
        good = good && ::ioctl(s, SIOCADDRT, &way) == 0;
        ::close(s);
        if (!good && f >= 0) ::close(f);
        return good ? f : -1;
    }

    // Packets go from the door to a rig behind the other one, or are only counted where there is none.
    Internet(Plan plan, int door, int rigs = -1) : m_plan(std::move(plan)), m_door(door), m_rigs(rigs), m_thread([this] { run(); }) {}
    ~Internet()
    {
        m_quit = true;
        m_thread.join();
        ::close(m_door);
        if (m_rigs >= 0) ::close(m_rigs);
    }
    // How long the way is between a port here and one there, there and back, or only as far as a router.
    double ms(std::uint16_t from, const kumori::Peer& to, int hop = 99) const { return ms(17, from, to.ip, htons(to.port), hop); }
    int arrived() const { return m_arrived; } // datagrams that got as far as the rig
    int sent() const { return m_sent; }
    std::size_t ports() const // from how many ports those came that arrived
    {
        std::scoped_lock hold(m_lock);
        return m_ports.size();
    }
    void change(Plan plan)
    {
        std::scoped_lock hold(m_lock);
        m_plan = std::move(plan);
    }

private:
    using Clock = std::chrono::steady_clock;

    static std::uint32_t mixed(std::uint32_t x)
    {
        x = (x ^ x >> 16) * 0x45d9f3bu;
        x = (x ^ x >> 16) * 0x45d9f3bu;
        return x ^ x >> 16;
    }
    // Ports as they are on the wire, or as they are here for `from`.
    double ms(int kind, std::uint16_t from, std::uint32_t ip, std::uint16_t to, int hop) const
    {
        std::scoped_lock hold(m_lock);
        double out = hop <= int(m_plan.hops.size()) ? m_plan.hops[std::size_t(hop - 1)] : m_plan.rig;
        std::uint32_t h = mixed(mixed(mixed(std::uint32_t(from) << 16 | to) ^ ip) ^ m_plan.salt ^ std::uint32_t(kind));
        for (const auto& f : m_plan.forks) {
            h = mixed(h + 0x9e3779b9u);
            if (hop > f.after) out += f.longer[h % f.longer.size()];
        }
        if (hop == 99) out += m_plan.back[mixed(h + 0x51ed270bu) % m_plan.back.size()];
        return out;
    }
    static std::uint16_t sum(const std::uint8_t* p, std::size_t n)
    {
        std::uint32_t s = 0;
        for (std::size_t i = 0; i + 1 < n; i += 2) s += std::uint32_t(p[i]) << 8 | p[i + 1];
        while (s >> 16) s = (s & 0xffff) + (s >> 16);
        return std::uint16_t(~s);
    }
    void post(double ms, int door, std::vector<std::uint8_t> packet) { m_mail.emplace(Clock::now() + std::chrono::nanoseconds(std::int64_t(ms * 1e6)), std::pair(door, std::move(packet))); }

    void out(std::vector<std::uint8_t> p)
    {
        const std::size_t head = (p[0] & 15) * 4u;
        if (p[0] >> 4 != 4 || p.size() < head + 8) return;
        std::uint32_t ip;
        std::uint16_t from, to;
        std::memcpy(&ip, &p[16], 4);
        std::memcpy(&from, &p[head], 2);
        std::memcpy(&to, &p[head + 2], 2);
        const int hops = p[8], kind = p[9];
        if (kind != 6 && kind != 17) return;
        if (kind == 17) ++m_sent;
        m_dice = mixed(m_dice + 1);
        const double sway = m_plan.sway * (m_dice % 1000) / 1000;
        if (kind == 17 && int(m_dice >> 10 & 1023) * 100 < m_plan.lost * 1024) return;
        if (hops > int(m_plan.hops.size())) {
            if (kind == 17) {
                ++m_arrived;
                std::scoped_lock hold(m_lock);
                m_ports.insert(from);
            }
            if (kind == 17 && m_plan.noUdp) return;
            // One half there and the other back, which is longer by what `back` has for it.
            if (m_rigs >= 0) post(ms(kind, ntohs(from), ip, to, 98) - m_plan.rig / 2 + sway, m_rigs, std::move(p));
            return;
        }
        if (m_plan.silent.contains(hops)) return;
        if (const auto few = m_plan.atOnce.find(hops); few != m_plan.atOnce.end()) {
            auto& [left, at] = m_left.try_emplace(hops, few->second, Clock::now()).first->second;
            for (const auto now = Clock::now(); at + std::chrono::milliseconds(10) <= now; at += std::chrono::milliseconds(10)) left = std::min(left + 1, few->second);
            if (!left) return;
            --left;
        }
        // "Its hops are used up", with the start of the packet it is about.
        std::vector<std::uint8_t> a(28 + head + 8);
        a[0] = 0x45;
        a[2] = std::uint8_t(a.size() >> 8);
        a[3] = std::uint8_t(a.size());
        a[8] = 64;
        a[9] = 1;
        const std::uint8_t router[] = {10, 201, 0, std::uint8_t(hops)};
        std::memcpy(&a[12], router, 4);
        std::memcpy(&a[16], &p[12], 4);
        a[20] = 11;
        std::copy_n(p.begin(), head + 8, a.begin() + 28);
        const auto seal = [&](std::size_t at, std::size_t from, std::size_t n) {
            const auto s = sum(&a[from], n);
            a[at] = std::uint8_t(s >> 8);
            a[at + 1] = std::uint8_t(s);
        };
        seal(10, 0, 20);
        seal(22, 20, a.size() - 20);
        post(ms(kind, ntohs(from), ip, to, hops) + sway, m_door, std::move(a));
    }

    // What the rig sends.
    void home(std::vector<std::uint8_t> p)
    {
        const std::size_t head = (p[0] & 15) * 4u;
        if (p[0] >> 4 != 4 || p.size() < head + 8) return;
        std::uint32_t ip;
        std::uint16_t from, to;
        std::memcpy(&ip, &p[12], 4);
        std::memcpy(&from, &p[head], 2);
        std::memcpy(&to, &p[head + 2], 2);
        const int kind = p[9];
        m_dice = mixed(m_dice + 1);
        if (kind == 17 && int(m_dice >> 10 & 1023) * 100 < m_plan.lost * 1024) return;
        const double longer = kind == 6 || kind == 17 ? ms(kind, ntohs(to), ip, from, 99) - ms(kind, ntohs(to), ip, from, 98) : 0;
        post(m_plan.rig / 2 + longer + m_plan.sway * (m_dice % 1000) / 1000, m_door, std::move(p));
    }

    void run()
    {
        std::vector<std::uint8_t> buffer(65536);
        while (!m_quit) {
            pollfd p[] = {{m_door, POLLIN, 0}, {m_rigs, POLLIN, 0}};
            const auto next = m_mail.empty() ? std::chrono::nanoseconds(20'000'000) : std::clamp<std::chrono::nanoseconds>(m_mail.begin()->first - Clock::now(), std::chrono::nanoseconds(0), std::chrono::nanoseconds(20'000'000));
            const timespec wait{0, long(next.count())};
            ::ppoll(p, 2, &wait, nullptr);
            for (ssize_t n; (n = ::read(m_door, buffer.data(), buffer.size())) > 0;) out({buffer.begin(), buffer.begin() + n});
            for (ssize_t n; m_rigs >= 0 && (n = ::read(m_rigs, buffer.data(), buffer.size())) > 0;) home({buffer.begin(), buffer.begin() + n});
            for (const auto now = Clock::now(); !m_mail.empty() && m_mail.begin()->first <= now; m_mail.erase(m_mail.begin())) {
                const auto& [door, packet] = m_mail.begin()->second;
                [[maybe_unused]] const auto taken = ::write(door, packet.data(), packet.size());
            }
        }
    }

    mutable std::mutex m_lock;
    Plan m_plan;
    const int m_door, m_rigs;
    std::uint32_t m_dice = 7;
    std::atomic<int> m_arrived{0}, m_sent{0};
    std::set<std::uint16_t> m_ports;
    std::map<int, std::pair<int, Clock::time_point>> m_left;
    std::multimap<Clock::time_point, std::pair<int, std::vector<std::uint8_t>>> m_mail;
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
};
