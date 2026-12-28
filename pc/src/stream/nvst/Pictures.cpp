#include "stream/nvst/Pictures.h"

#include "stream/nvst/Fec.h"

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace std::chrono_literals;

// Packets often arrive a little out of order. Asking at once would have the rig send, and count as
// lost, what is already on its way. Once the last repair packet has gone by, only the order can still
// be to blame, and a network that swaps none needs no more than the shorter wait.
static constexpr auto Grace = 4ms, GracePast = 1ms;
static constexpr auto Break = 6ms;
static constexpr int MostAsked = 3;
// A few missing packets are asked for twice in short order. Whatever lost them may well take what
// is sent again, and waiting to find that out costs another round trip.
static constexpr auto Twice = 10ms;
static constexpr std::size_t FewHoles = 24;
static constexpr std::size_t MostMade = 512;
static constexpr std::size_t MostHoles = 128; // more than this is an outage, and a fresh picture mends it sooner
static constexpr int EnoughAgreed = 4;

// Our clock at the rate of the one on the packets.
static double ticks(Pictures::Clock::time_point t) { return std::chrono::duration<double>(t.time_since_epoch()).count() * 90000; }

static double ms(Pictures::Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }

// ---- One packet ----

bool Pictures::isOne(View rtp)
{
    Reader r(rtp);
    const auto b0 = r.u8();
    r.skip(11 + (b0 & 0x0f) * 4);
    return b0 & 0x10 && r.be<std::uint16_t>() == 0x4753 && r.be<std::uint16_t>() == 4 && r.ok();
}

void Pictures::packet(View rtp, Clock::time_point now)
{
    Reader r(rtp);
    const auto b0 = r.u8();
    r.skip(1);
    const auto sequence16 = r.be<std::uint16_t>();
    const auto timestamp = r.be<std::uint32_t>(), ssrc = r.be<std::uint32_t>();
    r.skip((b0 & 0x0f) * 4);
    if (!(b0 & 0x10) || r.be<std::uint16_t>() != 0x4753 || r.be<std::uint16_t>() != 4) {
        ++m_counters.unread;
        return;
    }
    const auto places = r.le<std::uint32_t>(), index = r.le<std::uint32_t>(), flags = r.le<std::uint32_t>(), shape = r.le<std::uint32_t>();
    View payload = r.rest();
    if (!r.ok() || payload.empty()) {
        ++m_counters.unread;
        return;
    }
    if (b0 & 0x20 && payload.back() && payload.back() < payload.size()) payload = payload.first(payload.size() - payload.back());
    if (!m_counters.ssrc) m_counters.ssrc = ssrc;
    if (ssrc != m_counters.ssrc) {
        ++m_counters.unread;
        return;
    }

    m_now = now;
    ++m_counters.packets;
    m_counters.bytes += qint64(rtp.size());

    // Where it is in the stream, and what that says is missing.
    bool filled = false;
    Hole late;
    std::int64_t sequence = m_highest ? *m_highest + std::int16_t(sequence16 - std::uint16_t(*m_highest)) : sequence16;
    // A later picture cannot have an earlier number: the network was away for more than half a round of them.
    if (m_highest && sequence <= *m_highest && std::int32_t(index - m_newest) > 0) sequence += 65536;
    if (!m_highest || sequence > *m_highest) {
        if (m_highest && sequence > *m_highest + 1) {
            const auto gap = sequence - *m_highest - 1;
            ++m_counters.gaps;
            m_counters.longestGap = std::max(m_counters.longestGap, std::uint32_t(gap));
            if (gap + std::int64_t(m_holes.size()) > std::int64_t(MostHoles)) {
                m_counters.lost += gap + qint64(m_holes.size());
                m_holes.clear();
                m_frames.clear();
                m_next.reset();
                m_needKey = true;
                if (onKeyframeNeeded) onKeyframeNeeded();
            } else {
                for (auto s = std::max(*m_highest, m_settled) + 1; s < sequence; ++s) m_holes.emplace(s, Hole{now, {}, {}, 0});
            }
        }
        m_highest = sequence;
        m_counters.highest = sequence;
        const bool fresh = m_transit && timestamp != m_counters.timestamp; // the first of a picture
        m_counters.timestamp = timestamp;
        m_stamp = m_transit ? m_stamp + std::int32_t(timestamp - std::uint32_t(m_stamp)) : timestamp;
        const double transit = ticks(now) - double(m_stamp);
        if (m_transit) if (const double d = std::fabs(transit - *m_transit); d < 90000) m_counters.jitter += (d - m_counters.jitter) / 16;
        if (!m_transit) {
            m_least = m_leastNext = transit;
            m_leastAt = now;
        } else if (now - m_leastAt >= 15s) {
            m_least = std::exchange(m_leastNext, transit);
            m_swap /= 2;
            m_pause /= 2;
            m_leastAt = now;
        }
        m_least = std::min(m_least, transit);
        m_leastNext = std::min(m_leastNext, transit);
        m_transit = transit;
        if (fresh) {
            m_beat.picture(Clock::time_point(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(double(m_stamp) / 90000))));
            m_late.add((transit - m_least) / 90);
        }
        if (m_ways.size() < 4096) m_ways.push_back(transit);
    } else {
        ++m_counters.disordered;
        const auto hole = m_holes.find(sequence);
        if (hole == m_holes.end()) {
            const auto made = m_made.find(sequence);
            if (made != m_made.end()) {
                ++m_counters.cameAnyway;
                const double after = ms(now - made->second);
                m_after.add(after);
                if (after < m_rtt / 2) m_swap = std::max(m_swap, after);
                m_made.erase(made);
            }
            ++(m_next && index < *m_next ? m_counters.late : m_counters.twice);
            return;
        }
        if ((late = hole->second).asked) {
            ++m_counters.resent;
            m_again.add(ms(now - late.firstAt));
        }
        // One that is here before an answer can be was on its way all along. When nothing had overtaken
        // it, that was a pause.
        if (const double after = ms(now - late.since); after < m_rtt / 2) {
            double& usual = sequence <= m_guessed ? m_pause : m_swap;
            usual = std::max(usual, after);
        }
        filled = true;
        m_holes.erase(hole);
    }
    // Where it is in its picture. The place counts packets with picture data and wraps at 24 bits.
    const int percent = shape >> 4 & 0xff, shard = shape >> 12 & 0x3ff, sources = shape >> 22 & 0x3ff;
    const int current = flags >> 28 & 3, final = flags >> 30 & 3;
    const int repairs = (sources * percent + 99) / 100;
    const bool isRepair = percent && shard >= sources;
    const bool grouped = percent && sources && sources + repairs <= fec::MaxShards && shard < sources + repairs;
    if (isRepair && !grouped) {
        ++m_counters.unread;
        return;
    }
    if (isRepair) check(index, current, shard - sources, payload);
    if (m_next && index < *m_next) return;
    const auto [it, fresh] = m_frames.try_emplace(index);
    Frame& f = it->second;
    if (fresh) {
        f.start = f.end = sequence;
        f.began = now;
        f.stamp = m_stamp + std::int32_t(timestamp - std::uint32_t(m_stamp));
        f.lateBy = (ticks(now) - double(f.stamp) - m_least) / 90;
        m_counters.deepest = std::max(m_counters.deepest, std::uint32_t(m_frames.size()));
    }
    f.start = std::min(f.start, sequence - (grouped && !current ? shard : 0));
    if (!m_newest || std::int32_t(index - m_newest) >= 0) m_newest = index;
    if (grouped) m_passed = std::max(m_passed, sequence - shard + (shard == sources + repairs - 1 ? shard : -1));
    if (filled && late.asked) {
        f.again.push_back(sequence);
        f.askedAfter = std::max(f.askedAfter, ms(late.firstAt - late.since));
        f.answeredAfter = std::max(f.answeredAfter, ms(now - late.firstAt));
    } else if (filled) {
        ++f.swapped;
    }
    f.end = std::max(f.end, grouped ? sequence - shard + sources + repairs - 1 : sequence);
    if (!fresh && !filled && now - m_ticked <= Break) m_pause = std::max(m_pause, ms(now - f.ended));
    f.ended = now;
    if (!fresh) f.after += rtp.size();
    Block& b = f.blocks[current];

    if (isRepair) {
        if (!b.done) b.parity.emplace_back(shard - sources, Bytes(payload.begin(), payload.end()));
    } else {
        const auto place24 = std::int32_t(places >> 8);
        std::int64_t place = place24;
        if (m_place) place = *m_place + (std::int32_t(std::uint32_t(place24 - std::int32_t(*m_place & 0xffffff)) << 8) >> 8);
        m_place = std::max(m_place.value_or(place), place);
        if (!put(f, place, Bytes(payload.begin(), payload.end()))) return;
        if (flags & 4 && !current) f.first = place;
        if (flags & 2 && current == final) f.last = place;
        if (grouped) {
            b.first = place - shard;
            ++b.present;
        }
    }
    if (grouped) {
        b.sources = sources;
        b.repairs = repairs;
        b.start = sequence - shard;
        // Where a block is that lost every packet of its own follows from what came before it. Still
        // scenes have pictures of a single packet.
        if (isRepair && !b.present && !b.done) {
            const Block* const before = current ? &f.blocks[std::size_t(current - 1)] : nullptr;
            if (before && before->present && before->present == before->sources) b.first = before->first + before->sources, b.placed = true;
            else if (!current && m_endPlace && m_next == index) b.first = *m_endPlace + 1, b.placed = true;
        }
        if (b.present == sources) {
            settle(b);
            if (!isRepair && m_agreed >= 0 && m_agreed < EnoughAgreed) {
                m_sample = {index, current, repairs, {}};
                for (const View v : sourcesOf(f, b)) m_sample.sources.emplace_back(v.begin(), v.end());
            }
        } else if (!b.done && (b.present || b.placed) && b.present + int(b.parity.size()) >= sources) {
            repair(f, b, now);
            // The first and last of a picture are known by where they are.
            if (b.done && !current) f.first = b.first;
            if (b.done && current == final) f.last = b.first + sources - 1;
        }
    }
    drain();
}

bool Pictures::put(Frame& f, std::int64_t place, Bytes data)
{
    auto at = f.parts.end();
    while (at != f.parts.begin() && std::prev(at)->place > place) --at;
    if (at != f.parts.begin() && std::prev(at)->place == place) return false;
    f.parts.insert(at, {place, std::move(data)});
    return true;
}

// ---- Repair ----

std::vector<View> Pictures::sourcesOf(const Frame& f, const Block& b) const
{
    std::vector<View> out(std::size_t(b.sources));
    for (const auto& p : f.parts) if (const auto i = p.place - b.first; i >= 0 && i < b.sources) out[std::size_t(i)] = p.data;
    return out;
}

// The rest of a block that is whole need not come.
void Pictures::settle(const Block& b) { m_holes.erase(m_holes.lower_bound(b.start), m_holes.lower_bound(b.start + b.sources + b.repairs)); }

void Pictures::repair(Frame& f, Block& b, Clock::time_point now)
{
    if (m_agreed < EnoughAgreed) return;
    b.done = true;
    const auto have = sourcesOf(f, b);
    std::vector<fec::Shard> repairs;
    for (const auto& [row, data] : b.parity) repairs.push_back({row, data});
    auto made = fec::rebuild(have, repairs, b.repairs);
    if (made.empty()) {
        b.done = false;
        return;
    }
    // Read here, because `have` looks into the picture's own packets.
    std::vector<std::size_t> gone;
    for (std::size_t i = 0; i < have.size(); ++i) if (have[i].empty()) gone.push_back(i);
    ++m_counters.mended;
    for (std::size_t n = 0, run = 0; n < gone.size(); ++n) {
        const auto i = gone[n];
        put(f, b.first + std::int64_t(i), std::move(made[n]));
        ++m_counters.repaired;
        ++f.made;
        ++m_counters.where[i * 3 / have.size()];
        run = n && gone[n - 1] + 1 == i ? run + 1 : 1;
        m_counters.longestRun = std::max(m_counters.longestRun, int(run));
        m_made.emplace(b.start + std::int64_t(i), now);
        if (m_made.size() > MostMade) m_made.erase(m_made.begin());
    }
    settle(b);
    b.present = b.sources;
    b.parity.clear();
}

void Pictures::check(std::uint32_t frame, int block, int row, View data)
{
    if (m_agreed < 0 || m_agreed >= EnoughAgreed || m_sample.frame != frame || m_sample.block != block) return;
    m_sample.block = -1;
    const std::vector<View> have(m_sample.sources.begin(), m_sample.sources.end());
    if (std::ranges::any_of(have, [&](View v) { return v.size() > data.size(); })) return;
    m_agreed = std::ranges::equal(fec::parity(have, row, m_sample.repairs, data.size()), data) ? m_agreed + 1 : -1;
}

// ---- Handing on ----

void Pictures::forget(std::int64_t upTo)
{
    m_settled = std::max(m_settled, upTo);
    m_holes.erase(m_holes.begin(), m_holes.upper_bound(upTo));
}

void Pictures::drain()
{
    while (!m_frames.empty()) {
        const auto it = m_frames.begin();
        const std::uint32_t index = it->first;
        if (m_next && index < *m_next) {
            m_frames.erase(it);
            continue;
        }
        if (!it->second.whole()) return;
        // An earlier picture may still be on its way, unless nothing before this one is missing.
        const bool due = !m_next || index == *m_next || m_holes.empty() || m_holes.begin()->first >= it->second.start;
        if (!due) return;
        auto node = m_frames.extract(it);
        m_next = index + 1;
        m_endPlace = node.mapped().last;
        forget(node.mapped().end);
        hand(index, node.mapped());
    }
}

void Pictures::hand(std::uint32_t index, Frame& f)
{
    std::size_t size = 0;
    for (const auto& p : f.parts) size += p.data.size();
    Bytes raw;
    raw.reserve(size);
    for (const auto& p : f.parts) raw.insert(raw.end(), p.data.begin(), p.data.end());
    AccessUnit unit;
    unit.data = openPicture(m_codec, std::move(raw), unit.key);
    unit.frame = index;
    unit.came = f.began;
    // A small picture is over before there is anything to measure.
    if (const double took = std::chrono::duration<double, std::milli>(f.ended - f.began).count(); f.after > 16000 && took > 0.05) {
        const double kbps = std::min(double(f.after) * 8 / took, 1e6);
        m_kbps = m_kbps > 0 ? m_kbps * 0.95 + kbps * 0.05 : kbps;
    }
    // How much further apart, or closer together, two pictures were here than on the rig.
    const double way = ticks(f.ended) - double(f.stamp);
    if (const double off = m_wholeAt ? (way - *m_wholeAt) / 90 : 1000; std::fabs(off) < 75) {
        m_swaySquared += (off * off - m_swaySquared) / std::min(++m_swayed, 3600);
        m_counters.sway = 3 * std::sqrt(m_swaySquared);
    }
    m_wholeAt = way;
    m_took.add(ms(f.ended - f.began));
    if (!f.again.empty()) ++m_counters.waited;
    if (const double gap = ms(m_now - m_handedAt); m_handedAt != Clock::time_point{} && gap > m_worst.ms) {
        m_worst = {gap, double(f.stamp - m_handedStamp) / 90, f.lateBy, ms(f.ended - f.began), ms(m_now - f.ended)};
        for (const auto& b : f.blocks) m_worst.packets += b.sources, m_worst.repairs += b.repairs;
        std::ranges::sort(f.again);
        for (std::size_t i = 0, run = 0; i < f.again.size(); ++i) {
            run = i && f.again[i - 1] + 1 == f.again[i] ? run + 1 : 1;
            m_worst.run = std::max(m_worst.run, int(run));
        }
        m_worst.again = int(f.again.size());
        m_worst.made = f.made;
        m_worst.swapped = f.swapped;
        m_worst.askedAfter = f.askedAfter;
        m_worst.answeredAfter = f.answeredAfter;
    }
    m_handedAt = m_now;
    m_handedStamp = f.stamp;
    ++m_counters.pictures;
    if (unit.data.empty()) m_needKey = true;
    if (unit.key) m_needKey = false;
    if (m_needKey) {
        if (onKeyframeNeeded) onKeyframeNeeded();
        return;
    }
    onPicture(std::move(unit));
}

// When the end of a picture is lost, nothing shows it before the next one begins, which at 60 a second
// is a long time. The packets that did come say how many there are.
void Pictures::missTheEnd(Clock::time_point now)
{
    if (m_frames.empty() || !m_highest) return;
    const Frame& f = m_frames.rbegin()->second;
    // A picture's packets come close together. How close is seen all the time.
    const auto quiet = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(std::clamp(m_pause * 1.5, 2.0, std::max(5.0, m_counters.sway))));
    if (f.end <= *m_highest || f.whole() || now - std::max(f.ended, m_back) < quiet || f.end - *m_highest + std::int64_t(m_holes.size()) > std::int64_t(MostHoles)) return;
    for (auto s = *m_highest + 1; s <= f.end; ++s) m_holes.emplace(s, Hole{f.ended, {}, {}, 0});
    m_highest = m_guessed = f.end;
}

void Pictures::tick(Clock::time_point now, double rttMs)
{
    m_now = now;
    if (rttMs > 0) m_rtt = rttMs;
    // While something is missing this is called every millisecond. After a longer break it was the
    // reading that stood still, and what seems to be missing may lie there unread.
    if (now - std::exchange(m_ticked, now) > Break) m_back = now;
    missTheEnd(now);
    if (m_holes.empty()) {
        // Nothing is missing, yet the oldest picture never got whole: it began before we listened.
        if (m_frames.size() > 1 && !m_frames.begin()->second.whole()) giveUp();
        return;
    }
    const auto rtt = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(rttMs > 0 ? rttMs : 30));
    const auto again = rtt + 5ms;
    // Long enough for a second try to come. A fresh picture would take longer still.
    const auto longest = std::clamp<Clock::duration>(Grace + Twice + 2 * again, 80ms, 200ms);
    std::vector<std::uint16_t> wanted;
    bool lost = false;
    const auto past = std::clamp<Clock::duration>(std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(m_swap * 1.5)), GracePast, Grace);
    const bool few = m_holes.size() <= FewHoles;
    for (auto& [sequence, hole] : m_holes) {
        const auto since = std::max(hole.since, m_back);
        if (now - since > longest || (hole.asked == MostAsked && now - hole.askedAt > again)) {
            lost = true;
            break;
        }
        if (hole.asked == MostAsked || (hole.asked ? now - hole.askedAt < (hole.asked == 1 && few ? Clock::duration(Twice) : again) : now - since < (sequence <= m_passed ? past : Grace))) continue;
        if (wanted.size() == 64) break;
        wanted.push_back(std::uint16_t(sequence));
        if (hole.asked++) ++m_counters.askedAgain;
        else hole.firstAt = now;
        hole.askedAt = now;
    }
    if (lost) {
        giveUp();
        return;
    }
    if (wanted.empty()) return;
    ++m_counters.requests;
    m_counters.asked += qint64(wanted.size());
    if (onMissing) onMissing(wanted);
}

// The oldest missing packet is not coming, and any picture it was part of is lost with it.
void Pictures::giveUp()
{
    std::int64_t upTo = m_holes.empty() ? 0 : m_holes.begin()->first;
    const auto hole = m_holes.empty() ? *m_highest : upTo;
    bool broken = !m_next;
    while (!m_frames.empty()) {
        const auto it = m_frames.begin();
        const Frame& f = it->second;
        if (f.whole() || (f.start > hole && f.first)) break;
        upTo = std::max(upTo, f.end);
        m_next = it->first + 1;
        m_endPlace.reset();
        m_frames.erase(it);
        broken = true;
    }
    if (!m_frames.empty() && m_next && m_frames.begin()->first != *m_next) {
        // Whole pictures went missing in between.
        upTo = std::max(upTo, m_frames.begin()->second.start - 1);
        m_next = m_frames.begin()->first;
        m_endPlace.reset();
        broken = true;
    }
    m_counters.lost += std::distance(m_holes.begin(), m_holes.upper_bound(upTo));
    forget(upTo);
    if (broken) {
        m_needKey = true;
        if (onKeyframeNeeded) onKeyframeNeeded();
    }
    drain();
}

Pictures::Timing Pictures::timing(Clock::time_point now)
{
    Timing t;
    const double here = ticks(now);
    t.ownNow = std::uint32_t(std::int64_t(here));
    t.frame = m_next ? *m_next - 1 : 0;
    t.kbps = m_kbps;
    if (!m_transit) return t;
    double middle = *m_transit;
    if (!m_ways.empty()) {
        const auto at = m_ways.begin() + std::ptrdiff_t(m_ways.size() / 2);
        std::ranges::nth_element(m_ways, at);
        middle = *at;
        m_ways.clear();
    }
    t.rigNow = std::uint32_t(std::int64_t(here - m_least)) & 0x7fffffff;
    t.rigTypical = std::uint32_t(std::int64_t(here - middle)) & 0x7fffffff;
    t.behindUs = (*m_transit - m_least) * 1e6 / 90000;
    return t;
}

// ---- Inside a picture ----

static bool av1Key(View v)
{
    // A sequence header comes with every picture that can start a stream.
    while (v.size() >= 2) {
        const int type = v[0] >> 3 & 15;
        std::size_t at = v[0] & 4 ? 2 : 1, size = 0;
        if (!(v[0] & 2)) return type == 1;
        for (int i = 0; i < 8 && at < v.size(); ++i) {
            const auto b = v[at++];
            size |= std::size_t(b & 0x7f) << (7 * i);
            if (!(b & 0x80)) break;
        }
        if (type == 1) return true;
        if (at + size > v.size()) return false;
        v = v.subspan(at + size);
    }
    return false;
}

Bytes openPicture(Codec codec, Bytes raw, bool& key)
{
    key = false;
    if (codec == Codec::Av1) {
        const std::size_t header = raw.empty() ? 0 : raw[0] == 0x81 ? 20 : raw[0] == 0x01 ? 8 : 0;
        if (!header || raw.size() <= header) return {};
        if (header == 20) {
            // This form says how long the picture is. The last packet can be filled up past it.
            const auto length = Reader(View(raw).subspan(16)).le<std::uint32_t>();
            if (!length || length > raw.size() - header) return {};
            raw.resize(header + length);
        }
        raw.erase(raw.begin(), raw.begin() + std::ptrdiff_t(header));
        key = av1Key(raw);
        return raw;
    }
    // Everything before the first start code is the rig's header.
    std::size_t begin = raw.size(), last = 0;
    int lastType = -1;
    const std::uint8_t* const p = raw.data();
    for (std::size_t i = 2; i + 1 < raw.size(); ++i) {
        // Start codes end in 1, so jump from one 1 to the next.
        const void* hit = std::memchr(p + i, 1, raw.size() - 1 - i);
        if (!hit) break;
        i = std::size_t(static_cast<const std::uint8_t*>(hit) - p);
        if (p[i - 1] || p[i - 2]) continue;
        const std::size_t code = i >= 3 && !p[i - 3] ? i - 3 : i - 2;
        if (begin == raw.size()) {
            if (code > 64) return {};
            begin = code;
        }
        last = code;
        lastType = codec == Codec::H264 ? p[i + 1] & 0x1f : p[i + 1] >> 1 & 0x3f;
        key |= codec == Codec::H264 ? lastType == 5 : lastType >= 16 && lastType <= 21;
    }
    if (begin == raw.size()) return {};
    // A divider at the end belongs to the next picture.
    if (last > begin && lastType == (codec == Codec::H264 ? 9 : 35)) raw.resize(last);
    raw.erase(raw.begin(), raw.begin() + std::ptrdiff_t(begin));
    return raw;
}

} // namespace kumori
