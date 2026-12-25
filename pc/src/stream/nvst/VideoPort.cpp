#include "stream/nvst/VideoPort.h"

#include "stream/nvst/Srtp.h"
#include "stream/nvst/Stun.h"

#ifdef __linux__
#include <pthread.h>
#endif

namespace kumori {

using namespace std::chrono_literals;

VideoPort::~VideoPort()
{
    stop();
    if (m_srtp) srtp_dealloc(m_srtp);
}

void VideoPort::stop()
{
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
}

bool VideoPort::open() { return m_socket.open(8 << 20); }

const char* VideoPort::listen(const NvstDeal& deal)
{
    if (deal.videoKey.size() != 44) return "the key has the wrong length";
    m_deal = deal;
    srtp_policy_t policy{};
    if (deal.videoTag == 8) srtp_crypto_policy_set_aes_gcm_256_8_auth(&policy.rtp);
    else srtp_crypto_policy_set_aes_gcm_256_16_auth(&policy.rtp);
    policy.rtcp = policy.rtp;
    policy.ssrc.type = ssrc_any_inbound;
    policy.key = m_deal.videoKey.data();
    policy.window_size = 4096; // packets sent again come long after their neighbours
    if (!openSrtp(&m_srtp, policy)) return "srtp refused the key";
    m_thread = std::thread([this] { run(); });
    return nullptr;
}

Pictures::Counters VideoPort::counters() const
{
    std::scoped_lock hold(m_lock);
    return m_counters;
}

void VideoPort::run()
{
#ifdef __linux__
    pthread_setname_np(pthread_self(), "kumori-video");
#endif
    using Clock = Pictures::Clock;
    const std::string user = m_deal.videoUser + ":" + m_deal.localUser;
    alignas(16) std::array<std::uint8_t, 2048> buffer;
    Clock::time_point punchAt{}, began{}, ticked{};
    int punches = 0;
    while (!m_quit) {
        m_socket.wait(m_pictures.waiting() ? 2 : 10);
        auto now = Clock::now();
        if (m_punching) {
            if (!punches) began = now;
            if (now - began > 7s) {
                m_punching = false;
            } else if (now >= punchAt) {
                const Bytes request = stun::request(user, m_deal.remotePassword);
                for (const Peer& p : m_deal.peers) m_socket.send(request, p);
                punchAt = now + (++punches < 5 ? 27ms : 100ms);
            }
        }
        // Everything that has piled up, but never so long that the chasing below falls behind.
        for (int i = 0; i < 256; ++i) {
            Peer from;
            const auto datagram = m_socket.read(buffer, &from);
            if (datagram.empty()) break;
            if (from.ip != m_deal.peers[0].ip) continue;
            if (datagram.size() >= 4 && std::memcmp(datagram.data(), "PING", 4) == 0) {
                m_socket.send(View(reinterpret_cast<const std::uint8_t*>("PONG"), 4), from);
            } else if (stun::isMessage(datagram)) {
                if (stun::isRequest(datagram)) m_socket.send(stun::answer(datagram, from, m_deal.localPassword), from);
            } else if (datagram.size() > 12 && datagram[0] >> 6 == 2) {
                int size = int(datagram.size());
                if (srtp_unprotect(m_srtp, datagram.data(), &size) != srtp_err_status_ok) continue;
                m_pictures.packet(View(datagram.data(), std::size_t(size)), Clock::now());
            }
        }
        now = Clock::now();
        if (now - ticked < 1ms) continue;
        ticked = now;
        m_pictures.tick(now, m_rtt);
        std::scoped_lock hold(m_lock);
        m_counters = m_pictures.counters();
    }
}

} // namespace kumori
