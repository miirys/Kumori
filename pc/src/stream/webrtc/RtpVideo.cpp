#include "stream/webrtc/RtpVideo.h"

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace std::chrono_literals;

static constexpr std::uint8_t StartCode[] = {0, 0, 0, 1};
static constexpr std::uint32_t OwnSsrc = 1;

// ---- Joining packets into pictures ----

Bytes joinH264(const std::vector<View>& parts, bool& key)
{
    Bytes out;
    key = false;
    const auto unit = [&](std::uint8_t header) {
        out.insert(out.end(), std::begin(StartCode), std::end(StartCode));
        const int type = header & 0x1f;
        if (type == 5 || type == 7) key = true;
    };
    for (const View p : parts) {
        if (p.empty()) continue;
        const int type = p[0] & 0x1f;
        if (type >= 1 && type <= 23) {
            unit(p[0]);
            out.insert(out.end(), p.begin(), p.end());
        } else if (type == 24) { // several units in one packet
            Reader r(p.subspan(1));
            while (r.left() > 2) {
                const auto n = r.be<std::uint16_t>();
                const View u = r.bytes(n);
                if (!r.ok()) return {};
                if (u.empty()) continue;
                unit(u[0]);
                out.insert(out.end(), u.begin(), u.end());
            }
        } else if (type == 28 && p.size() > 2) { // one unit over several packets
            if (p[1] & 0x80) {
                const std::uint8_t header = (p[0] & 0xe0) | (p[1] & 0x1f);
                unit(header);
                out.push_back(header);
            } else if (out.empty()) {
                return {};
            }
            out.insert(out.end(), p.begin() + 2, p.end());
        }
    }
    return out;
}

Bytes joinHevc(const std::vector<View>& parts, bool& key)
{
    Bytes out;
    key = false;
    const auto unit = [&](int type) {
        out.insert(out.end(), std::begin(StartCode), std::end(StartCode));
        if ((type >= 16 && type <= 21) || type == 32) key = true;
    };
    for (const View p : parts) {
        if (p.size() < 3) continue;
        const int type = (p[0] >> 1) & 0x3f;
        if (type == 48) {
            Reader r(p.subspan(2));
            while (r.left() > 2) {
                const auto n = r.be<std::uint16_t>();
                const View u = r.bytes(n);
                if (!r.ok()) return {};
                if (u.empty()) continue;
                unit((u[0] >> 1) & 0x3f);
                out.insert(out.end(), u.begin(), u.end());
            }
        } else if (type == 49) {
            if (p[2] & 0x80) {
                const int inner = p[2] & 0x3f;
                unit(inner);
                out.push_back(std::uint8_t((p[0] & 0x81) | (inner << 1)));
                out.push_back(p[1]);
            } else if (out.empty()) {
                return {};
            }
            out.insert(out.end(), p.begin() + 3, p.end());
        } else if (type < 48) {
            unit(type);
            out.insert(out.end(), p.begin(), p.end());
        }
    }
    return out;
}

static std::size_t leb128(View v, std::uint64_t& value)
{
    value = 0;
    for (std::size_t i = 0; i < std::min<std::size_t>(v.size(), 8); ++i) {
        value |= std::uint64_t(v[i] & 0x7f) << (7 * i);
        if (!(v[i] & 0x80)) return i + 1;
    }
    return 0;
}

static void putLeb128(Bytes& out, std::uint64_t v)
{
    do {
        std::uint8_t b = v & 0x7f;
        v >>= 7;
        out.push_back(v ? b | 0x80 : b);
    } while (v);
}

Bytes joinAv1(const std::vector<View>& parts, bool& key)
{
    key = false;
    std::vector<Bytes> obus;
    bool open = false; // the last one goes on in the next packet
    for (const View p : parts) {
        if (p.empty()) continue;
        const std::uint8_t head = p[0];
        const bool continues = head & 0x80, more = head & 0x40;
        const int count = (head >> 4) & 3;
        View rest = p.subspan(1);
        if (continues != open) return {};
        for (int i = 0; !rest.empty(); ++i) {
            std::uint64_t size = rest.size();
            // With a count given, the last element runs to the end of the packet.
            if (count == 0 || i < count - 1) {
                const auto used = leb128(rest, size);
                if (!used || size > rest.size() - used) return {};
                rest = rest.subspan(used);
            }
            const View piece = rest.first(size);
            rest = rest.subspan(size);
            if (i == 0 && continues) obus.back().insert(obus.back().end(), piece.begin(), piece.end());
            else obus.emplace_back(piece.begin(), piece.end());
        }
        open = more;
    }
    if (open) return {};
    // On the wire each unit leaves out its length. The decoder wants it back.
    Bytes out{0x12, 0x00};
    for (const Bytes& o : obus) {
        if (o.empty()) continue;
        const int type = (o[0] >> 3) & 0x0f;
        if (type == 2 || type == 8) continue; // delimiters and tile lists
        if (type == 1) key = true;
        const std::size_t header = o[0] & 0x04 ? 2 : 1;
        if (o.size() < header) return {};
        if (o[0] & 0x02) {
            out.insert(out.end(), o.begin(), o.end());
            continue;
        }
        out.push_back(o[0] | 0x02);
        if (header == 2) out.push_back(o[1]);
        putLeb128(out, o.size() - header);
        out.insert(out.end(), o.begin() + std::ptrdiff_t(header), o.end());
    }
    return out.size() > 2 ? out : Bytes();
}

// ---- Receiving ----

RtpVideo::RtpVideo(const Setup& setup, std::function<void(AccessUnit)> onUnit, std::function<void(Bytes)> sendRtcp)
    : m_setup(setup), m_onUnit(std::move(onUnit)), m_send(std::move(sendRtcp)) {}

RtpVideo::Counters RtpVideo::counters() const
{
    std::scoped_lock hold(m_lock);
    return m_counters;
}

void RtpVideo::packet(View rtp, Clock::time_point now)
{
    if (rtp.size() < 12 || (rtp[0] >> 6) != 2) return;
    Reader r(rtp);
    const auto b0 = r.u8(), b1 = r.u8();
    const auto sequence = r.be<std::uint16_t>();
    const auto timestamp = r.be<std::uint32_t>();
    const auto ssrc = r.be<std::uint32_t>();
    r.skip((b0 & 0x0f) * 4);
    std::optional<std::uint16_t> transport;
    if (b0 & 0x10) {
        const auto profile = r.be<std::uint16_t>();
        const auto words = r.be<std::uint16_t>();
        Reader x(r.bytes(words * 4u));
        const bool longForm = (profile & 0xfff0) == 0x1000;
        while ((profile == 0xbede || longForm) && x.left() > 0) {
            const auto h = x.u8();
            if (h == 0) continue;
            const int id = longForm ? h : h >> 4;
            if (!longForm && id == 15) break;
            const View v = x.bytes(longForm ? x.u8() : (h & 0x0f) + 1u);
            if (id == m_setup.feedbackExtension && v.size() >= 2) transport = std::uint16_t(v[0] << 8 | v[1]);
        }
    }
    View payload = r.rest();
    if (!r.ok()) return;
    if ((b0 & 0x20) && !payload.empty()) {
        const std::size_t padding = payload.back();
        payload = payload.first(padding <= payload.size() ? payload.size() - padding : 0);
    }
    const int type = b1 & 0x7f;
    const bool marker = b1 & 0x80;

    {
        std::unique_lock hold(m_lock);
        if (transport) {
            std::int64_t s = *transport;
            if (m_arrivalHighest) s = *m_arrivalHighest + std::int16_t(std::uint16_t(*transport) - std::uint16_t(*m_arrivalHighest));
            m_arrivalHighest = std::max(m_arrivalHighest.value_or(s), s);
            // One from before all that is remembered says nothing the rig still wants to know.
            const bool stale = m_arrivalNext && s < *m_arrivalNext && (m_arrivals.empty() || s < m_arrivals.begin()->first);
            if (!stale) {
                m_arrivals.emplace(s, now);
                m_arrivalNext = std::min(m_arrivalNext.value_or(s), s);
            }
        }
        const auto extend = [this](std::uint16_t s) { return m_highest ? *m_highest + std::int16_t(s - std::uint16_t(*m_highest)) : std::int64_t(s) + 65536; };
        ++m_counters.packets;
        m_counters.bytes += qint64(rtp.size());
        if (type == m_setup.payload) {
            m_ssrc = ssrc;
            const double arrival = std::chrono::duration<double>(now - m_epoch).count() * 90000;
            const double transit = arrival - timestamp;
            if (m_transit && std::abs(transit - *m_transit) < 90000 * 5) m_jitter += (std::abs(transit - *m_transit) - m_jitter) / 16;
            m_transit = transit;
            m_counters.jitterMs = m_jitter / 90;
            store(extend(sequence), timestamp, marker, payload, now, false);
        } else if (type == m_setup.resend && payload.size() > 2 && m_highest) {
            // A resent packet starts with the number it had the first time.
            store(extend(std::uint16_t(payload[0] << 8 | payload[1])), timestamp, marker, payload.subspan(2), now, true);
        }
        dispatch(hold);
    }
}

// A packet and a timeout can each finish a picture. Whoever started handing them on
// keeps going until both lots have reached the decoder.
void RtpVideo::dispatch(std::unique_lock<std::mutex>& hold)
{
    if (m_sending || m_ready.empty()) return;
    m_sending = true;
    std::vector<AccessUnit> ready;
    while (!m_ready.empty()) {
        ready.swap(m_ready);
        hold.unlock();
        for (auto& u : ready) m_onUnit(std::move(u));
        ready.clear();
        hold.lock();
    }
    m_sending = false;
}

void RtpVideo::store(std::int64_t s, std::uint32_t timestamp, bool marker, View payload, Clock::time_point now, bool resent)
{
    if (!m_highest) {
        m_highest = s;
        m_first = m_next = s;
    }
    if (s < m_next || m_waiting.contains(s)) return;
    if (s > *m_highest) {
        // Past a jump this wide the sender has started over or the network was away.
        if (s - *m_highest > 1500) {
            m_waiting.clear();
            m_holes.clear();
            m_picture.clear();
            m_broken = true;
            m_next = s;
            pli(now);
        } else {
            for (std::int64_t h = *m_highest + 1; h < s; ++h) m_holes.emplace(h, Hole{now, {}, 0});
        }
        m_highest = s;
    }
    if (const auto hole = m_holes.find(s); hole != m_holes.end()) {
        if (resent && hole->second.asked == 1) {
            const double ms = std::chrono::duration<double, std::milli>(now - hole->second.askedAt).count();
            m_resendMs = m_resendMs < 0 ? ms : m_resendMs * 0.8 + ms * 0.2;
        }
        m_holes.erase(hole);
    }
    m_waiting.emplace(s, Slot{Bytes(payload.begin(), payload.end()), timestamp, marker});
    drain(now);
}

void RtpVideo::drain(Clock::time_point)
{
    for (auto it = m_waiting.begin(); it != m_waiting.end() && it->first == m_next; it = m_waiting.erase(it), ++m_next) {
        // A new time without the end mark of the last picture ends it all the same.
        if (!m_picture.empty() && m_picture.front().timestamp != it->second.timestamp) finishPicture();
        const bool last = it->second.marker;
        m_picture.push_back(std::move(it->second));
        if (last) finishPicture();
    }
}

void RtpVideo::finishPicture()
{
    std::vector<View> parts;
    parts.reserve(m_picture.size());
    for (const auto& s : m_picture) if (!s.payload.empty()) parts.emplace_back(s.payload);
    AccessUnit unit;
    if (!parts.empty()) {
        unit.data = m_setup.codec == Codec::H264 ? joinH264(parts, unit.key) : m_setup.codec == Codec::Hevc ? joinHevc(parts, unit.key) : joinAv1(parts, unit.key);
    }
    m_picture.clear();
    if (unit.data.empty()) {
        // Packets that only fill time are no loss.
        if (!parts.empty()) m_broken = true;
        return;
    }
    if (unit.key) m_broken = false;
    if (m_broken) {
        m_wantKey = true;
        return;
    }
    m_ready.push_back(std::move(unit));
}

// What is still missing after this long will not come in time to matter. Everything up to the next
// packet in hand is let go, and a fresh picture is asked for.
void RtpVideo::giveUp(Clock::time_point now)
{
    const auto next = m_waiting.begin();
    if (next == m_waiting.end()) return;
    m_counters.lost += next->first - m_next;
    m_holes.erase(m_holes.begin(), m_holes.lower_bound(next->first));
    m_next = next->first;
    m_picture.clear();
    m_broken = true;
    drain(now);
    pli(now);
}

void RtpVideo::tick(Clock::time_point now, double rttMs)
{
    {
        std::unique_lock hold(m_lock);
        if (!m_highest) return;
        // What the rig really took the last few times beats any other measure.
        const double way = m_resendMs > 0 ? m_resendMs : rttMs > 0 ? rttMs : 40;
        const auto rtt = std::chrono::microseconds(std::int64_t(std::clamp(way, 5.0, 300.0) * 1000));
        // Two chances for the packet to be sent again, and no longer than a player would notice.
        const auto patience = std::clamp<Clock::duration>(rtt * 5 / 2 + 20ms, 60ms, 250ms);
        while (!m_holes.empty() && now - m_holes.begin()->second.since > patience) giveUp(now);

        Writer w;
        std::vector<std::pair<std::uint16_t, std::uint16_t>> asks;
        for (auto& [s, h] : m_holes) {
            // Packets often just arrive in another order, so the first few milliseconds say nothing.
            const bool due = h.asked == 0 ? now - h.since >= 3ms : now - h.askedAt >= rtt + rtt / 4 + 5ms;
            if (!due || h.asked >= 6) continue;
            ++h.asked;
            h.askedAt = now;
            ++m_counters.asked;
            const auto low = std::uint16_t(s);
            if (!asks.empty() && std::uint16_t(low - asks.back().first) <= 16) asks.back().second |= std::uint16_t(1u << (std::uint16_t(low - asks.back().first) - 1));
            else asks.emplace_back(low, 0);
            if (asks.size() >= 64) break;
        }
        if (!asks.empty()) {
            w.u8(0x81).u8(205).be(std::uint16_t(2 + asks.size())).be(OwnSsrc).be(m_ssrc);
            for (const auto& [first, mask] : asks) w.be(first).be(mask);
            m_send(w.take());
        }
        if (m_wantKey) pli(now);
        if (now - m_reportAt >= 1s) sendReport(now);
        if (m_setup.feedbackExtension >= 0 && now - m_arrivalsAt >= 50ms) sendArrivals(now);
        if (m_setup.wantsBitrate && now - m_bitrateAt >= 1s) {
            m_bitrateAt = now;
            sendBitrate();
        }
        dispatch(hold);
    }
}

void RtpVideo::askForKeyframe()
{
    std::scoped_lock hold(m_lock);
    m_wantKey = true;
}

void RtpVideo::pli(Clock::time_point now)
{
    m_wantKey = true;
    if (!m_ssrc || now - m_pliAt < 250ms) return;
    m_pliAt = now;
    m_wantKey = false;
    m_send(Writer().u8(0x81).u8(206).be(std::uint16_t(2)).be(OwnSsrc).be(m_ssrc).take());
}

void RtpVideo::senderReport(View rtcp, Clock::time_point now)
{
    std::scoped_lock hold(m_lock);
    for (Reader r(rtcp); r.left() >= 4;) {
        r.u8();
        const auto type = r.u8();
        const auto words = r.be<std::uint16_t>();
        const View body = r.bytes(words * 4u);
        if (type != 200 || body.size() < 12) continue;
        Reader b(body);
        if (b.be<std::uint32_t>() != m_ssrc) continue;
        const auto seconds = b.be<std::uint32_t>(), fraction = b.be<std::uint32_t>();
        m_senderReport = seconds << 16 | fraction >> 16;
        m_senderReportAt = now;
    }
}

void RtpVideo::sendReport(Clock::time_point now)
{
    m_reportAt = now;
    if (!m_ssrc) return;
    const std::int64_t expected = *m_highest - m_first + 1;
    const std::int64_t missing = std::int64_t(m_holes.size()) + m_counters.lost, received = expected - missing;
    const std::int64_t newly = expected - m_expectedBefore, got = received - m_receivedBefore;
    m_expectedBefore = expected;
    m_receivedBefore = received;
    const auto fraction = newly > 0 && got < newly ? std::uint8_t(std::min<std::int64_t>(255, (newly - got) * 256 / newly)) : std::uint8_t(0);
    const auto since = m_senderReport ? std::uint32_t(std::chrono::duration<double>(now - m_senderReportAt).count() * 65536) : 0u;
    Writer w;
    w.u8(0x81).u8(201).be(std::uint16_t(7)).be(OwnSsrc).be(m_ssrc);
    w.be((std::uint32_t(fraction) << 24) | std::uint32_t(std::clamp<std::int64_t>(missing, 0, 0x7fffff)));
    w.be(std::uint32_t(*m_highest)).be(std::uint32_t(m_jitter)).be(m_senderReport).be(since);
    m_send(w.take());
}

// When each packet came in, in the form the sender's bandwidth estimate reads.
void RtpVideo::sendArrivals(Clock::time_point now)
{
    m_arrivalsAt = now;
    // A packet that came late is reported together with those after it, although they were in an
    // earlier report. Left out, they would read as lost, and the rig would cut the bitrate.
    while (m_arrivalNext) {
        const auto start = m_arrivals.lower_bound(*m_arrivalNext);
        if (start == m_arrivals.end()) break;
        const std::int64_t base = start->first;
        const auto last = std::prev(m_arrivals.end())->first;
        const auto count = std::uint16_t(std::min<std::int64_t>(last - base + 1, 700));
        const auto ticks = [this](Clock::time_point t) { return std::chrono::duration_cast<std::chrono::microseconds>(t - m_epoch).count() / 250; };
        const std::int64_t reference = ticks(start->second) / 256; // 64 ms steps
        std::int64_t at = reference * 256;
        std::vector<std::uint8_t> symbols(count, 0);
        Writer deltas;
        for (std::uint16_t i = 0; i < count; ++i) {
            const auto it = m_arrivals.find(base + i);
            if (it == m_arrivals.end()) continue;
            const std::int64_t d = std::clamp<std::int64_t>(ticks(it->second) - at, -32768, 32767);
            at += d;
            symbols[i] = d >= 0 && d <= 255 ? 1 : 2;
            if (symbols[i] == 1) deltas.u8(std::uint8_t(d));
            else deltas.be(std::int16_t(d));
        }
        m_arrivalNext = base + count;
        Writer w;
        w.u8(0x80 | 15).u8(205).be(std::uint16_t(0)).be(OwnSsrc).be(m_ssrc).be(std::uint16_t(base)).be(count);
        w.u8(std::uint8_t(reference >> 16)).u8(std::uint8_t(reference >> 8)).u8(std::uint8_t(reference)).u8(m_arrivalCount++);
        for (std::size_t i = 0; i < symbols.size(); i += 7) {
            std::uint16_t chunk = 0xc000; // seven symbols of two bits
            for (std::size_t k = 0; k < 7; ++k) if (i + k < symbols.size()) chunk |= std::uint16_t(symbols[i + k] << (12 - 2 * k));
            w.be(chunk);
        }
        w.bytes(deltas);
        const std::size_t padding = (4 - w.size() % 4) % 4;
        if (padding) {
            w.zeros(padding - 1).u8(std::uint8_t(padding));
            w[0] |= 0x20;
        }
        const auto words = std::uint16_t(w.size() / 4 - 1);
        w[2] = std::uint8_t(words >> 8);
        w[3] = std::uint8_t(words);
        m_send(w.take());
    }
    while (!m_arrivals.empty() && m_arrivals.begin()->first < m_arrivalNext.value_or(0) && now - m_arrivals.begin()->second > 500ms) m_arrivals.erase(m_arrivals.begin());
}

void RtpVideo::sendBitrate()
{
    if (!m_ssrc) return;
    std::uint32_t mantissa = std::uint32_t(m_setup.kbps) * 1000;
    std::uint32_t exponent = 0;
    for (; mantissa > 0x3ffff; mantissa >>= 1) ++exponent;
    Writer w;
    w.u8(0x8f).u8(206).be(std::uint16_t(5)).be(OwnSsrc).be(std::uint32_t(0)).text("REMB");
    w.be(std::uint32_t(1u << 24 | exponent << 18 | mantissa)).be(m_ssrc);
    m_send(w.take());
}

} // namespace kumori
