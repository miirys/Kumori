#pragma once

#include "stream/nvst/Deal.h"
#include "stream/nvst/Pictures.h"

#include <mutex>
#include <thread>

typedef struct srtp_ctx_t_ srtp_ctx_t;

namespace kumori {

// The socket the pictures come in on, and the thread that reads it.
class VideoPort {
public:
    explicit VideoPort(Codec codec) : m_pictures(codec) {}
    ~VideoPort();

    bool open();
    std::uint16_t port() const { return m_socket.port(); }
    // Set before listening. Called on the port's thread.
    Pictures& pictures() { return m_pictures; }
    // Why it cannot work, or nothing.
    const char* listen(const NvstDeal& deal);
    // Opens the way for the rig's packets. It has to happen just before PLAY, because that is when
    // the rig looks where to send them.
    void punch() { m_punching = true; }
    // Waits for the thread. After this nothing more is called.
    void stop();
    void setRtt(double ms) { m_rtt = ms; }
    Pictures::Counters counters() const;
    // What has come in, in numbers only: for the log, when no picture does.
    struct Heard {
        std::atomic<int> replies{0}, asks{0}, media{0}, locked{0}, strangers{0}, other{0}, sent{0}, unsent{0};
    };
    const Heard& heard() const { return m_heard; }

private:
    void run();
    bool unlock(std::span<std::uint8_t> datagram, int& size);

    Udp m_socket;
    NvstDeal m_deal;
    srtp_ctx_t* m_srtp = nullptr;
    // The same key with the other length of proof. A rig does not always say which one it uses, so
    // until a packet has opened, both are tried.
    srtp_ctx_t* m_spare = nullptr;
    Heard m_heard;
    Pictures m_pictures;
    std::atomic<bool> m_quit{false}, m_punching{false};
    std::atomic<double> m_rtt{-1};
    mutable std::mutex m_lock;
    Pictures::Counters m_counters;
    std::thread m_thread;
};

} // namespace kumori
