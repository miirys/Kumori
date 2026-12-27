#pragma once

#include "stream/Bytes.h"
#include "stream/media/VideoDecoder.h"

#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <optional>

namespace kumori {

// Receives one video stream over RTP: puts packets in order, asks for the ones that went missing,
// joins them into pictures and hands those on the moment they are whole. Nothing is held back to
// smooth things out; a game wants the newest picture now.
class RtpVideo {
public:
    using Clock = std::chrono::steady_clock;

    struct Setup {
        Codec codec = Codec::H264;
        int payload = -1, resend = -1;
        int feedbackExtension = -1;
        bool wantsBitrate = false;
        int kbps = 20000;
    };
    struct Counters {
        qint64 packets = 0, bytes = 0, lost = 0, asked = 0;
        double jitterMs = -1;
    };

    RtpVideo(const Setup& setup, std::function<void(AccessUnit)> onUnit, std::function<void(Bytes)> sendRtcp);

    void packet(View rtp, Clock::time_point now);
    void senderReport(View rtcp, Clock::time_point now);
    // Call every few milliseconds: chases missing packets and sends the reports that are due.
    void tick(Clock::time_point now, double rttMs);
    // The decoder needs a fresh picture. Asked for at most four times a second.
    void askForKeyframe();
    Counters counters() const;

private:
    struct Slot {
        Bytes payload;
        std::uint32_t timestamp = 0;
        bool marker = false;
    };
    struct Hole {
        Clock::time_point since, askedAt;
        int asked = 0;
    };

    void store(std::int64_t sequence, std::uint32_t timestamp, bool marker, View payload, Clock::time_point now, bool resent);
    void drain(Clock::time_point now);
    void finishPicture();
    void dispatch(std::unique_lock<std::mutex>& hold);
    void giveUp(Clock::time_point now);
    void sendReport(Clock::time_point now);
    void sendArrivals(Clock::time_point now);
    void sendBitrate();
    void pli(Clock::time_point now);

    const Setup m_setup;
    const std::function<void(AccessUnit)> m_onUnit;
    const std::function<void(Bytes)> m_send;
    mutable std::mutex m_lock;

    std::uint32_t m_ssrc = 0;
    std::optional<std::int64_t> m_highest; // extended sequence numbers from here on
    std::int64_t m_first = 0, m_next = 0;
    std::map<std::int64_t, Slot> m_waiting;
    std::map<std::int64_t, Hole> m_holes;

    std::vector<Slot> m_picture;
    bool m_broken = true; // the current picture misses a part, or nothing whole has come yet

    std::vector<AccessUnit> m_ready; // handed on outside the lock
    bool m_sending = false;

    // Arrival times for the rig's own bandwidth estimate.
    std::map<std::int64_t, Clock::time_point> m_arrivals; // the last half second, reported or not
    std::optional<std::int64_t> m_arrivalHighest, m_arrivalNext;
    std::uint8_t m_arrivalCount = 0;
    Clock::time_point m_epoch = Clock::now();

    Clock::time_point m_reportAt{}, m_arrivalsAt{}, m_bitrateAt{}, m_pliAt{};
    bool m_wantKey = false;
    std::uint32_t m_senderReport = 0;
    Clock::time_point m_senderReportAt{};
    double m_jitter = 0;
    double m_resendMs = -1; // how long the rig takes to send a packet again
    std::optional<double> m_transit;
    std::int64_t m_expectedBefore = 0, m_receivedBefore = 0;
    Counters m_counters;
};

// Joins the RTP payloads of one picture into what the decoder reads. Empty when they do not fit
// together. `key` is set for a picture that needs none before it.
Bytes joinH264(const std::vector<View>& parts, bool& key);
Bytes joinHevc(const std::vector<View>& parts, bool& key);
Bytes joinAv1(const std::vector<View>& parts, bool& key);

} // namespace kumori
