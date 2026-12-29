#include "stream/nvst/Udp.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <mstcpip.h>
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <linux/sockios.h>
#include <time.h>
#endif

namespace kumori {

#ifdef _WIN32
using Handle = SOCKET;
static void shut(Handle h) { closesocket(h); }
static int waitOn(pollfd* p, int ms, int n = 1) { return WSAPoll(p, ULONG(n), ms); }
static void startNetwork()
{
    static const int started = [] {
        WSADATA about;
        return WSAStartup(MAKEWORD(2, 2), &about);
    }();
    (void)started;
}
#else
using Handle = int;
static void shut(Handle h) { ::close(h); }
static int waitOn(pollfd* p, int ms, int n = 1) { return ::poll(p, nfds_t(n), ms); }
static void startNetwork() {}
#endif

static sockaddr_in addressOf(const Peer& p)
{
    sockaddr_in a{};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = p.ip;
    a.sin_port = htons(p.port);
    return a;
}

Peer Peer::of(const std::string& address, std::uint16_t port)
{
    in_addr a{};
    if (inet_pton(AF_INET, address.c_str(), &a) != 1) return {};
    return {a.s_addr, port};
}

Udp::~Udp()
{
    if (m_handle != -1) shut(Handle(m_handle));
}

bool Udp::open(int receiveBuffer)
{
    startNetwork();
    const Handle h = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (std::intptr_t(h) == -1) return false;
    m_handle = std::intptr_t(h);
#ifdef _WIN32
    u_long on = 1;
    ioctlsocket(h, FIONBIO, &on);
    // Otherwise one datagram the other end was not ready for turns up as an error when reading.
    BOOL report = FALSE;
    DWORD written = 0;
    WSAIoctl(h, SIO_UDP_CONNRESET, &report, sizeof report, nullptr, 0, &written, nullptr, nullptr);
#else
    ::fcntl(h, F_SETFL, ::fcntl(h, F_GETFL) | O_NONBLOCK);
    ::fcntl(h, F_SETFD, FD_CLOEXEC);
#endif
    // A 4K picture comes as one burst. The system caps this at what it allows.
    ::setsockopt(h, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&receiveBuffer), sizeof receiveBuffer);
    sockaddr_in a = addressOf({});
    socklen_t length = sizeof a;
    if (::bind(h, reinterpret_cast<sockaddr*>(&a), sizeof a) != 0 || ::getsockname(h, reinterpret_cast<sockaddr*>(&a), &length) != 0) return false;
    m_port = ntohs(a.sin_port);
    return true;
}

void Udp::limitHops([[maybe_unused]] int hops) const
{
#ifdef __linux__
    const int far = hops ? hops : -1, hear = hops > 0; // -1 is the system's own number
    ::setsockopt(m_handle, IPPROTO_IP, IP_TTL, &far, sizeof far);
    ::setsockopt(m_handle, IPPROTO_IP, IP_RECVERR, &hear, sizeof hear); // turning it off drops what is left
    // All but the news of it, which would fail the next packet sent.
    int news = 0;
    socklen_t length = sizeof news;
    if (!hops) ::getsockopt(m_handle, SOL_SOCKET, SO_ERROR, &news, &length);
#endif
}

bool Udp::send(View data, const Peer& to) const
{
    const sockaddr_in a = addressOf(to);
    // A datagram the network cannot take now is a lost one, and everything here copes with loss.
    return ::sendto(Handle(m_handle), reinterpret_cast<const char*>(data.data()), data.size(), 0, reinterpret_cast<const sockaddr*>(&a), sizeof a) >= 0;
}

bool Udp::wait(int ms) const
{
    pollfd p{Handle(m_handle), POLLIN, 0};
    return waitOn(&p, ms) > 0;
}

std::vector<bool> Udp::wait(std::span<const Udp* const> any, int ms)
{
    std::vector<pollfd> all;
    for (const auto* one : any) all.push_back({Handle(one->m_handle), POLLIN, 0});
    std::vector<bool> out(all.size());
    if (waitOn(all.data(), ms, int(all.size())) > 0) for (std::size_t i = 0; i < all.size(); ++i) out[i] = all[i].revents != 0;
    return out;
}

Udp::Room Udp::room() const
{
    Room r;
#ifdef __linux__
    std::uint32_t about[16]{};
    socklen_t length = sizeof about;
    if (::getsockopt(m_handle, SOL_SOCKET, SO_MEMINFO, about, &length) == 0 && length >= 9 * sizeof about[0]) r = {int(about[1]), int(about[8])};
#endif
    return r;
}

double Udp::layMs() const
{
#ifdef __linux__
    timeval came{};
    timespec now{};
    if (::ioctl(int(m_handle), SIOCGSTAMP, &came) == 0 && ::clock_gettime(CLOCK_REALTIME, &now) == 0) return double(now.tv_sec - came.tv_sec) * 1e3 + double(now.tv_nsec) / 1e6 - double(came.tv_usec) / 1e3;
#endif
    return 0;
}

std::span<std::uint8_t> Udp::read(std::span<std::uint8_t> buffer, Peer* from) const
{
    sockaddr_in a{};
    socklen_t length = sizeof a;
    const auto n = ::recvfrom(Handle(m_handle), reinterpret_cast<char*>(buffer.data()), buffer.size(), 0, reinterpret_cast<sockaddr*>(&a), &length);
    if (n <= 0) return {};
    if (from) *from = {a.sin_addr.s_addr, ntohs(a.sin_port)};
    return buffer.first(std::size_t(n));
}

} // namespace kumori
