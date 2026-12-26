#pragma once

#include "stream/media/VideoDecoder.h"

#include <array>
#include <chrono>
#include <functional>
#include <map>
#include <optional>

namespace kumori {

// Puts the native route's video packets back together into pictures. Every packet says which
// picture it belongs to and where in it, so nothing waits for its turn: a picture is handed on as
// soon as its last missing piece is there, whether that came late, was sent again or was worked
// out from the repair packets.
class Pictures {
public:
    using Clock = std::chrono::steady_clock;

    struct Counters {
        qint64 packets = 0, bytes = 0, pictures = 0;
        qint64 lost = 0;      // never came and could not be worked out
        qint64 repaired = 0;  // worked out from repair packets
        qint64 disordered = 0, late = 0, twice = 0, gaps = 0;
        qint64 requests = 0, asked = 0, askedAgain = 0, resent = 0;
        std::uint32_t longestGap = 0, deepest = 0;
        std::uint32_t timestamp = 0; // the newest packet's, 90 kHz
        std::int64_t highest = 0;    // its sequence number, counted on past 16 bits
        std::uint32_t ssrc = 0;
        double jitter = 0; // in ticks of 90 kHz
    };

    explicit Pictures(Codec codec) : m_codec(codec) {}

    // One decrypted packet.
    // Whether a packet carries what the rig adds to every packet of a picture.
    static bool isOne(View rtp);
    void packet(View rtp, Clock::time_point now);
    // Chases what is missing. Call every few milliseconds while `waiting()`, and now and then else.
    void tick(Clock::time_point now, double rttMs);
    bool waiting() const { return !m_holes.empty() || !m_frames.empty(); }
    const Counters& counters() const { return m_counters; }

    std::function<void(AccessUnit)> onPicture;
    // These packets are wanted again.
    std::function<void(const std::vector<std::uint16_t>&)> onMissing;
    // A picture was lost, and those that build on it with it.
    std::function<void()> onKeyframeNeeded;

private:
    struct Part {
        std::int64_t place; // counts every packet with picture data in the stream
        Bytes data;
    };
    struct Block {
        int sources = 0, repairs = 0, present = 0;
        std::int64_t first = 0;    // place of its first packet
        bool done = false;
        std::vector<std::pair<int, Bytes>> parity;
    };
    struct Frame {
        std::vector<Part> parts; // in order
        std::optional<std::int64_t> first, last;
        std::array<Block, 4> blocks;
        std::int64_t start = 0, end = 0; // sequence numbers it spans, as far as is known
        bool whole() const { return first && last && std::int64_t(parts.size()) == *last - *first + 1; }
    };
    struct Hole {
        Clock::time_point since, askedAt;
        int asked = 0;
    };

    bool put(Frame& f, std::int64_t place, Bytes data);
    void repair(Frame& f, Block& b);
    void check(std::uint32_t frame, int block, int row, View parity);
    std::vector<View> sourcesOf(const Frame& f, const Block& b) const;
    void drain();
    void hand(std::uint32_t index, Frame& f);
    void giveUp();
    void forget(std::int64_t upTo);

    const Codec m_codec;
    std::map<std::uint32_t, Frame> m_frames;
    std::map<std::int64_t, Hole> m_holes;
    std::optional<std::uint32_t> m_next; // the picture that is due
    std::optional<std::int64_t> m_highest, m_place;
    bool m_needKey = true;
    // A block that came whole shows whether the repair packets are made the way we think. Until a
    // few have agreed none are used, so a rig that does it differently costs nothing.
    struct Sample {
        std::uint32_t frame = 0;
        int block = -1, repairs = 0;
        std::vector<Bytes> sources;
    } m_sample;
    int m_agreed = 0; // negative once one did not
    std::optional<double> m_transit;
    Counters m_counters;
};

// Takes the rig's own header off a picture and finds out whether it needs none before it.
// Empty when there is no picture in it.
Bytes openPicture(Codec codec, Bytes raw, bool& key);

} // namespace kumori
