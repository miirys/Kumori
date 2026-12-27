#include "stream/nvst/VideoPort.h"

#include "core/Thread.h"
#include "stream/nvst/Srtp.h"
#include "stream/nvst/Stun.h"

namespace kumori {

using namespace std::chrono_literals;

VideoPort::~VideoPort()
{
    stop();
    if (m_srtp) srtp_dealloc(m_srtp);
    if (m_spare) srtp_dealloc(m_spare);
}

void VideoPort::stop()
{
    {
        std::scoped_lock hold(m_work);
        m_quit = true;
    }
    if (m_thread.joinable()) m_thread.join();
}

bool VideoPort::open() { return m_socket.open(8 << 20); }

const char* VideoPort::listen(const NvstDeal& deal)
{
    if (deal.videoKey.size() != 44) return "the key has the wrong length";
    m_deal = deal;
    const auto with = [this](srtp_ctx_t** out, int tag) {
        srtp_policy_t policy{};
        if (tag == 8) srtp_crypto_policy_set_aes_gcm_256_8_auth(&policy.rtp);
        else srtp_crypto_policy_set_aes_gcm_256_16_auth(&policy.rtp);
        policy.rtcp = policy.rtp;
        policy.ssrc.type = ssrc_any_inbound;
        policy.key = m_deal.videoKey.data();
        policy.window_size = 4096; // packets sent again come long after their neighbours
        return openSrtp(out, policy);
    };
    if (!with(&m_srtp, deal.videoTag) || !with(&m_spare, deal.videoTag == 8 ? 16 : 8)) return "srtp refused the key";
    m_thread = std::thread([this] { run(); });
    return nullptr;
}

Pictures::Counters VideoPort::counters() const
{
    std::scoped_lock hold(m_lock);
    return m_counters;
}

Pictures::Timing VideoPort::timing()
{
    std::scoped_lock hold(m_work);
    return m_pictures.timing(Pictures::Clock::now());
}

Pictures::Rhythm VideoPort::rhythm()
{
    std::scoped_lock hold(m_work);
    return m_pictures.rhythm();
}

bool VideoPort::take(std::span<std::uint8_t> datagram)
{
    int size = int(datagram.size());
    if (!unlock(datagram, size)) return false;
    m_pictures.packet(View(datagram.data(), std::size_t(size)), Pictures::Clock::now());
    return true;
}

void VideoPort::give(View packet)
{
    std::scoped_lock hold(m_work);
    if (m_quit) return;
    ++m_heard.shared;
    m_pictures.packet(packet, Pictures::Clock::now());
    chase(Pictures::Clock::now());
}

int VideoPort::attend()
{
    std::scoped_lock hold(m_work);
    if (m_quit) return 5;
    chase(Pictures::Clock::now());
    return m_pictures.waiting() ? 1 : 5;
}

bool VideoPort::offer(std::span<std::uint8_t> datagram)
{
    std::scoped_lock hold(m_work);
    if (m_quit || !m_srtp || datagram.size() <= 12 || !take(datagram)) return false;
    ++m_heard.shared;
    chase(Pictures::Clock::now());
    return true;
}

// Asks for what is missing. Where pictures come on the bundle's socket this one is silent and its
// thread mostly asleep, so the packets that do come set it off as well.
void VideoPort::chase(Pictures::Clock::time_point now)
{
    if (now - m_chased < 1ms) return;
    m_chased = now;
    m_pictures.tick(now, m_rtt);
    std::scoped_lock hold(m_lock);
    m_counters = m_pictures.counters();
}

bool VideoPort::unlock(std::span<std::uint8_t> datagram, int& size)
{
    if (!m_spare) return srtp_unprotect(m_srtp, datagram.data(), &size) == srtp_err_status_ok;
    const Bytes before(datagram.begin(), datagram.end()); // a failed try can leave the packet changed
    if (srtp_unprotect(m_srtp, datagram.data(), &size) != srtp_err_status_ok) {
        std::ranges::copy(before, datagram.begin());
        size = int(datagram.size());
        if (srtp_unprotect(m_spare, datagram.data(), &size) != srtp_err_status_ok) return false;
        std::swap(m_srtp, m_spare);
    }
    srtp_dealloc(std::exchange(m_spare, nullptr));
    return true;
}

void VideoPort::run()
{
    nameStreamThread("kumori-video");
    using Clock = Pictures::Clock;
    const std::string user = m_deal.videoUser + ":" + m_deal.localUser;
    alignas(16) std::array<std::uint8_t, 2048> buffer;
    Clock::time_point punchAt{}, began{};
    const auto ask = [this](const std::string& name, const Peer& to) { ++(m_socket.send(stun::request(name, m_deal.remotePassword), to) ? m_heard.sent : m_heard.unsent); };
    int punches = 0;
    while (!m_quit) {
        const bool waiting = [this] {
            std::scoped_lock hold(m_work);
            return m_pictures.waiting();
        }();
        m_socket.wait(m_heard.shared ? 30 : waiting ? 2 : 10);
        auto now = Clock::now();
        if (m_punching) {
            if (!punches) began = now;
            if (now - began > 7s) {
                m_punching = false;
            } else if (now >= punchAt) {
                for (const Peer& p : m_deal.peers) ask(user, p);
                punchAt = now + (++punches < 5 ? 27ms : 100ms);
            }
        }
        // Everything that has piled up, but never so long that the chasing below falls behind.
        for (int i = 0; i < 256; ++i) {
            Peer from;
            const auto datagram = m_socket.read(buffer, &from);
            if (datagram.empty()) break;
            // Pictures may come from another address than the one that was named. The key says
            // whether they are the rig's.
            if (from.ip != m_deal.peers[0].ip) ++m_heard.strangers;
            if (datagram.size() >= 4 && std::memcmp(datagram.data(), "PING", 4) == 0) {
                m_socket.send(View(reinterpret_cast<const std::uint8_t*>("PONG"), 4), from);
            } else if (stun::isMessage(datagram)) {
                if (stun::isRequest(datagram)) {
                    ++m_heard.asks;
                    m_socket.send(stun::answer(datagram, from, m_deal.localPassword), from);
                } else {
                    ++m_heard.replies;
                }
            } else if (datagram.size() > 12 && datagram[0] >> 6 == 2) {
                ++m_heard.media;
                std::scoped_lock hold(m_work);
                if (!take(datagram)) ++m_heard.locked;
            } else {
                ++m_heard.other;
            }
        }
        now = Clock::now();
        std::scoped_lock work(m_work);
        // Only whoever reads the pictures knows that nothing lies unread.
        if (!m_heard.shared) chase(now);
    }
}

} // namespace kumori
