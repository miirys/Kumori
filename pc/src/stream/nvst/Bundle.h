#pragma once

#include "stream/nvst/Deal.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <thread>

typedef struct srtp_ctx_t_ srtp_ctx_t;
typedef struct ssl_st SSL;
typedef struct ssl_ctx_st SSL_CTX;
typedef struct bio_st BIO;
struct socket;

namespace kumori {

// The second socket of the native route: sound next to a DTLS connection, and in that an SCTP
// association with the control, input and feedback channels.
class Bundle {
public:
    // The rig knows each channel by its number as well as its name.
    enum Channel : std::uint16_t { Control = 0, LooseControl = 6, Input = 10, Cursor = 12, Feedback = 14 };

    Bundle(int channels, bool muted) : m_wanted(channels), m_muted(muted) {}
    ~Bundle();

    bool open();
    std::uint16_t port() const { return m_socket.port(); }
    Udp::Room room() const { return m_socket.room(); }
    const std::string& fingerprint() const { return m_fingerprint; }
    const char* start(const NvstDeal& deal);

    // Any thread. False when the channel is not open.
    bool send(Channel channel, View message);
    bool command(Channel channel, std::uint16_t code, View payload);
    // For the log, when no picture comes.
    int replies() const { return m_replies; }
    int sounds() const { return m_sounds; }
    bool isOpen(Channel channel) const { return m_open & (1u << channel); }
    // The rig has said yes to every channel a stream needs.
    bool ready() const { return m_asking && (m_open & m_asking) == m_asking; }
    void setMuted(bool muted);
    // The rig may change what it sends during a game.
    void setLayout(const AudioLayout& layout);
    int audioChannels() const { return m_heard; }

    struct Sent {
        std::uint32_t messages = 0, failed = 0;
        std::uint64_t bytes = 0;
    };
    std::map<std::uint16_t, Sent> sent() const;

    // All on the bundle's thread. Set before starting.
    std::function<void(std::uint16_t code, View payload)> onCommand;
    // A message about the pointer. The rig words them as it does for a browser.
    std::function<void(View message)> onPointer;
    // A media packet that is not sound. True when somebody could use it.
    std::function<bool(std::span<std::uint8_t> packet)> onOther;
    // A packet of a picture, locked with the same key as the sound and opened already.
    std::function<void(View packet)> onPicture;
    std::function<void()> onTick; // a few times in each hundredth of a second at most
    std::function<void(const char* why)> onFailed;

private:
    struct Message {
        std::uint16_t channel;
        std::uint32_t kind;
        Bytes data;
    };
    friend struct SctpHooks;

    void run();
    void shake();
    void readRecords(View datagram);
    void establish();
    void openChannels();
    void hear(const Message& m);
    void sound(std::span<std::uint8_t> packet);
    void makeAudio();
    bool put(std::uint16_t channel, std::uint32_t kind, View data);
    void fail(const char* why);

    const int m_wanted;
    std::atomic<bool> m_muted;
    Udp m_socket;
    NvstDeal m_deal;
    std::string m_fingerprint;
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
    bool m_failed = false;

    std::mutex m_tls; // around every use of the connection
    SSL_CTX* m_context = nullptr;
    SSL* m_ssl = nullptr;
    View m_inbox; // the datagram being read
    bool m_shaken = false;

    std::shared_mutex m_sctp; // held alone only to take the socket away
    socket* m_association = nullptr;
    std::uintptr_t m_id = 0; // what the SCTP library knows this one by
    std::mutex m_mailLock;
    std::vector<Message> m_mail;
    std::map<std::uint16_t, Message> m_partial;
    std::atomic<bool> m_up{false}, m_gone{false};
    bool m_asked = false;
    std::atomic<std::uint32_t> m_open{0}, m_asking{0}; // a bit for each channel
    mutable std::mutex m_sentLock;
    std::map<std::uint16_t, Sent> m_sent;

    srtp_ctx_t* m_srtp = nullptr;
    std::mutex m_audioLock;
    std::unique_ptr<AudioOut> m_audio;
    std::optional<AudioLayout> m_layout;
    std::thread m_opening;
    std::optional<std::uint32_t> m_soundFrom, m_pictureFrom, m_otherFrom; // who sends which
    std::set<std::uint32_t> m_met; // the senders that the log has
    std::atomic<int> m_heard{0}, m_replies{0}, m_sounds{0};
    std::chrono::steady_clock::time_point m_firstSound{};
    std::optional<std::pair<std::uint16_t, std::uint32_t>> m_lastSound;
    std::uint32_t m_step = 240; // samples in one packet
};

} // namespace kumori
