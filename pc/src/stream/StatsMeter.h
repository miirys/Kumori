#pragma once

#include "stream/Engine.h"
#include "stream/media/PictureFeed.h"
#include "stream/media/VideoDecoder.h"

#include <chrono>

namespace kumori {

// Turns the running totals of a stream into the rates the statistics show.
class StatsMeter {
public:
    struct Totals {
        qint64 packets = 0, bytes = 0, lost = 0, frames = 0;
        double jitterMs = -1, rttMs = -1;
    };

    StreamStats read(const EngineConfig& c, const Totals& t, const VideoDecoder* decoder)
    {
        const auto now = std::chrono::steady_clock::now();
        const double span = std::chrono::duration<double>(now - m_at).count();
        if (m_at.time_since_epoch().count() && span < 0.4) return m_last;
        const auto d = decoder ? decoder->counters() : VideoDecoder::Counters();
        StreamStats s;
        s.width = d.size.isEmpty() ? c.mode.width : d.size.width();
        s.height = d.size.isEmpty() ? c.mode.height : d.size.height();
        s.targetFps = c.mode.fps;
        s.refreshHz = c.displayHz;
        s.rttMs = t.rttMs;
        s.jitterMs = t.jitterMs;
        s.decodeMs = d.milliseconds;
        s.decoder = d.way;
        s.bits = d.bits;
        s.hdr = d.hdr;
        s.packetsReceived = t.packets;
        s.packetsLost = t.lost;
        s.framesDecoded = d.decoded;
        s.framesShown = c.feed->presented();
        s.framesDropped = c.feed->dropped();
        if (m_at.time_since_epoch().count()) {
            const auto rate = [span](qint64 a, qint64 b) { return std::max(0.0, double(a - b) / span); };
            s.fps = rate(t.frames, m_totals.frames);
            s.decodedFps = rate(d.decoded, m_last.framesDecoded);
            s.shownFps = rate(s.framesShown, m_last.framesShown);
            s.mbps = rate(t.bytes, m_totals.bytes) * 8 / 1e6;
            const double got = double(t.packets - m_totals.packets), gone = double(std::max<qint64>(0, t.lost - m_totals.lost));
            s.lossPct = got + gone > 0 ? gone * 100 / (got + gone) : 0;
        }
        m_at = now;
        m_totals = t;
        return m_last = s;
    }

private:
    std::chrono::steady_clock::time_point m_at{};
    Totals m_totals;
    StreamStats m_last;
};

} // namespace kumori
