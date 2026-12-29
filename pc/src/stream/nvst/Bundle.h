#pragma once

#include "stream/nvst/Deal.h"

#include <array>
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
    enum Channel : std::uint16_t { Control = 0, Custom = 2, LooseControl = 6, Input = 10 };

    Bundle(int channels, float volume) : m_wanted(channels), m_volume(volume) {}
    ~Bundle();

    // With a socket that is open already, or one of its own.
    bool open(std::unique_ptr<Udp> socket);
    std::uint16_t port() const { return m_socket->port(); }
    Udp::Room room() const { return m_socket->room(); }
    // Whether a late packet was late or only read late: the longest this thread was away from the
    // socket since it was last asked, for how much of that it had no processor, how many pages had to
    // come back from the disk, and the longest a packet lay there. The bundle's thread.
    struct Away {
        double ms = 0, crowded = 0, lay = 0;
        long pages = 0;
        int times = 0; // over 4 ms
    };
    Away away() { return std::exchange(m_away, {}); }
    const std::string& fingerprint() const { return m_fingerprint; }
    const char* start(const NvstDeal& deal);

    // Any thread. False when the channel is not open.
    // In its channel's order, as soon as it is there, or that and not sent again when it is lost.
    enum Manner { InTurn, AnyTurn, Once };
    bool send(Channel channel, View message, Manner how = InTurn);
    bool command(Channel channel, std::uint16_t code, View payload, Manner how = InTurn);
    // For the log, when no picture comes.
    int replies() const { return m_replies; }
    // The way there and back that the pictures and the input take, or -1 before the first measurement:
    // by the rig's answers to what opens the way, or else by those on the control channels.
    double rttMs() const { return m_rtt > 0 ? m_rtt : m_channelRtt; }
    double channelRttMs() const { return m_channelRtt; }
    // How long the rig took to answer each step of the two handshakes, in milliseconds: the first there is
    // to know of the way there and back on this very socket. Numbers for the log.
    std::string steps() const;
    int sounds() const { return m_sounds; }
    bool isOpen(Channel channel) const { return m_open & (1u << channel); }
    // The rig has said yes to every channel a stream needs.
    bool ready() const { return m_asking && (m_open & m_asking) == m_asking; }
    void setVolume(float volume);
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
    // A media packet that is not sound. True when somebody could use it.
    std::function<bool(std::span<std::uint8_t> packet)> onOther;
    // A packet of a picture, locked with the same key as the sound and opened already.
    std::function<void(View packet)> onPicture;
    std::function<int()> onWait; // before each wait: how many milliseconds it may take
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
    void noteAway(double ms);
    void shake();
    void readRecords(View datagram);
    void establish();
    void openChannels();
    void hear(const Message& m);
    void sound(std::span<std::uint8_t> packet);
    void answered(View reply);
    void measure();
    void makeAudio();
    bool put(std::uint16_t channel, std::uint32_t kind, View data, Manner manner = InTurn);
    void fail(const char* why);

    const int m_wanted;
    std::atomic<float> m_volume;
    std::unique_ptr<Udp> m_socket;
    NvstDeal m_deal;
    std::string m_fingerprint;
    std::atomic<bool> m_quit{false};
    std::thread m_thread;
    bool m_failed = false;

    mutable std::mutex m_tls; // around every use of the connection
    SSL_CTX* m_context = nullptr;
    SSL* m_ssl = nullptr;
    View m_inbox; // the datagram being read
    bool m_shaken = false;
    std::chrono::steady_clock::time_point m_spoke{}; // the last step on our side, until it is answered
    bool m_repeated = false; // that step was sent more than once
    std::vector<double> m_steps;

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
    std::chrono::steady_clock::time_point m_pictureAt{}; // the last one that opened
    int m_recounts = 0;
    // The last few requests the rig was sent: how each begins, and when.
    std::array<std::pair<std::array<std::uint8_t, 12>, std::chrono::steady_clock::time_point>, 8> m_requests;
    std::size_t m_request = 0;
    std::atomic<double> m_rtt{-1}, m_channelRtt{-1};
    std::set<std::uint32_t> m_met; // the senders that the log has
    std::atomic<int> m_heard{0}, m_replies{0}, m_sounds{0};
    std::chrono::steady_clock::time_point m_firstSound{};
    std::optional<std::pair<std::uint16_t, std::uint32_t>> m_lastSound;
    std::uint32_t m_step = 240; // samples in one packet
    Away m_away;
    double m_crowded = 0; // as it was when last looked at
    long m_pages = 0;
};

} // namespace kumori
