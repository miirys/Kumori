#pragma once

#include "stream/media/Evenness.h"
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
        qint64 mended = 0;                  // blocks with a repaired packet in them
        std::array<qint64, 3> where{};      // repaired in the first, middle and last third of a block
        int longestRun = 0;                 // most repaired packets next to each other
        qint64 cameAnyway = 0;              // came by themselves after they had been worked out
        qint64 waited = 0;                  // pictures that needed a packet sent again
        qint64 unread = 0;                  // from the pictures' sender, but not as we know them
        std::uint32_t longestGap = 0, deepest = 0;
        std::uint32_t timestamp = 0; // the newest packet's, 90 kHz
        std::int64_t highest = 0;    // its sequence number, counted on past 16 bits
        std::uint32_t ssrc = 0;
        double jitter = 0; // in ticks of 90 kHz
        double sway = 0;   // how unevenly whole pictures come: three standard deviations, in ms
    };

    // How packets travel, for the reports the rig steers by. Its clock runs at 90 kHz and is read
    // from the packets; how far it is from ours is the shortest way one has taken lately.
    struct Timing {
        std::uint32_t frame = 0;      // the newest picture's number
        std::uint32_t rigNow = 0;     // the rig's clock as we make it out
        std::uint32_t rigTypical = 0; // the same from the middle of the ways since last time
        std::uint32_t ownNow = 0;     // our clock at the same rate
        double behindUs = 0;          // how much longer than the shortest the last one took
        double kbps = 0;              // how fast a picture's packets come in
    };
    // What there is to report since this was last asked.
    Timing timing(Clock::time_point now);

    // The longest wait between two pictures as they are handed to the decoder, and what made it. When
    // the screen saw a longer one, it came about after this.
    struct Wait {
        double ms = 0;     // since the picture before
        double rig = 0;    // the same by the rig's clock
        double first = 0;  // how much longer than the shortest way its first packet took
        double whole = 0;  // from its first packet to its last missing one
        double behind = 0; // from there until those before it were done
        int packets = 0, repairs = 0; // what the rig sent of it
        int again = 0, run = 0, made = 0, swapped = 0; // came when asked for and the most of those in a row, worked out, only out of order
        double askedAfter = 0, answeredAfter = 0;      // the first request, and how long its packet took
    };

    // For the log: how evenly the rig made its pictures, by its own clock, and how much longer than
    // the shortest way the first packet of each took to get here.
    struct Rhythm {
        Evenness::Report rig;
        Spread::Report way;
        Spread::Report after; // how long after their repair packets came by themselves
        Spread::Report again; // how long one that was asked for took
        Wait worst;
        Spread::Report took;  // from a picture's first packet to the one that made it whole
    };
    Rhythm rhythm() { return {m_beat.take(), m_late.take(), m_after.take(), m_again.take(), std::exchange(m_worst, {}), m_took.take()}; }

    explicit Pictures(Codec codec) : m_codec(codec) { m_beat.setFps(1000); } // measured against its own usual step

    // Whether a packet carries what the rig adds to every packet of a picture.
    static bool isOne(View rtp);
    // One decrypted packet.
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
        std::int64_t start = 0;    // and its sequence number
        bool done = false, placed = false;
        std::vector<std::pair<int, Bytes>> parity;
    };
    struct Frame {
        std::vector<Part> parts; // in order
        std::optional<std::int64_t> first, last;
        std::array<Block, 4> blocks;
        std::int64_t start = 0, end = 0; // sequence numbers it spans, as far as is known
        Clock::time_point began{}, ended{}; // its first and its newest packet
        std::size_t after = 0; // bytes that came after the first packet
        std::int64_t stamp = 0;
        std::vector<std::int64_t> again; // the packets that came because they were asked for
        int made = 0, swapped = 0;
        double lateBy = 0, askedAfter = 0, answeredAfter = 0; // for the log
        bool whole() const { return first && last && std::int64_t(parts.size()) == *last - *first + 1; }
    };
    struct Hole {
        Clock::time_point since, askedAt, firstAt; // seen, last asked for, first asked for
        int asked = 0;
    };

    bool put(Frame& f, std::int64_t place, Bytes data);
    void repair(Frame& f, Block& b, Clock::time_point now);
    void settle(const Block& b);
    void missTheEnd(Clock::time_point now);
    void check(std::uint32_t frame, int block, int row, View parity);
    std::vector<View> sourcesOf(const Frame& f, const Block& b) const;
    void drain();
    void hand(std::uint32_t index, Frame& f);
    void giveUp();
    void forget(std::int64_t upTo);

    const Codec m_codec;
    std::map<std::uint32_t, Frame> m_frames;
    std::map<std::int64_t, Hole> m_holes;
    std::map<std::int64_t, Clock::time_point> m_made; // the last ones that were worked out, and when
    std::int64_t m_settled = -1;  // nothing up to here is needed any more
    double m_swap = 0;            // how long packets have been overtaken by others lately, in ms
    double m_pause = 0;           // the longest pause inside a picture lately, in ms
    std::int64_t m_guessed = -1;  // up to here packets are only known from what their picture said of itself
    Clock::time_point m_ticked{}, m_back{}; // the last look at what is missing, and the first one after a long break
    double m_rtt = 30;
    std::int64_t m_passed = -1;   // up to here every repair packet has had its turn
    std::uint32_t m_newest = 0;
    std::optional<std::int64_t> m_endPlace; // the last place of the picture handed on last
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
    std::optional<double> m_transit; // the newest packet's way, in ticks, by two clocks that disagree
    std::int64_t m_stamp = 0;        // the newest time on a packet, counted on past 32 bits
    // The shortest way of the last half minute or so. Two clocks drift apart, so one from the
    // beginning of a long game would make every packet look late.
    double m_least = 0, m_leastNext = 0;
    Clock::time_point m_leastAt{};
    std::vector<double> m_ways; // since they were last asked for
    std::optional<double> m_wholeAt; // the way of the last whole picture, in ticks
    double m_swaySquared = 0;
    int m_swayed = 0;
    Evenness m_beat;
    Spread m_late, m_after, m_again, m_took;
    Wait m_worst;
    Clock::time_point m_now{}, m_handedAt{};
    std::int64_t m_handedStamp = 0;
    double m_kbps = 0;
    Counters m_counters;
};

// Takes the rig's own header off a picture and finds out whether it needs none before it.
// Empty when there is no picture in it.
Bytes openPicture(Codec codec, Bytes raw, bool& key);

} // namespace kumori
