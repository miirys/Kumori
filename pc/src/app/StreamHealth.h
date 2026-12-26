#pragma once

#include <QString>

#include <algorithm>
#include <optional>

// The judgements behind the low frame rate note and the idle timer, apart from the player so they
// can be tested without a stream.
namespace kumori {

enum class Shortfall { None, Display, Arriving, Dropping };

// Watches the rate on screen against the stream's. It only counts once it has lasted, so one hitch
// says nothing.
class FrameHealth {
public:
    static constexpr double Hold = 5, Share = 0.9;
    static constexpr int Quiet = 600; // seconds into a game before anything is said

    Shortfall update(double now, int target, double shown, double decoded, double refresh, bool followsGame = false)
    {
        const Shortfall cause = why(target, shown, decoded, refresh, followsGame);
        if (cause == Shortfall::None) {
            reset();
            return cause;
        }
        if (!m_since) m_since = now;
        return now - *m_since >= Hold ? cause : Shortfall::None;
    }
    void reset() { m_since.reset(); }
    std::optional<double> since() const { return m_since; }

    // A native rig sends a picture when the game has drawn one, so with nothing lost on the way a
    // lower rate is the game's own. Only half the rate or less is worth a word then.
    static Shortfall why(int target, double shown, double decoded, double refresh, bool followsGame = false)
    {
        if (target <= 0) return Shortfall::None;
        // A display slower than a fast stream is a choice, not a fault.
        if (refresh > 1 && refresh < std::min(target, 60) - 1.5) return Shortfall::Display;
        const double want = (refresh > 1 ? std::min(double(target), refresh) : target) * Share;
        const double rate = shown >= 0 ? shown : decoded;
        if (rate < 0 || rate >= want) return Shortfall::None;
        if (followsGame && decoded >= target * 0.5 && decoded < target * Share)
            return rate < std::min(decoded, refresh > 1 ? refresh : decoded) * Share ? Shortfall::Dropping : Shortfall::None;
        if (decoded >= 0 && decoded < target * Share) return Shortfall::Arriving;
        return shown < 0 ? Shortfall::Arriving : Shortfall::Dropping;
    }

    static QString words(Shortfall s, int target, double shown, double decoded, double refresh)
    {
        using namespace Qt::StringLiterals;
        switch (s) {
        case Shortfall::None: return {};
        case Shortfall::Display:
            return u"Your display is set to %1 Hz, so the stream can\u2019t reach %2 fps"_s.arg(refresh, 0, 'f', 0).arg(target);
        case Shortfall::Arriving:
            return (decoded >= 0 ? u"Only %1 of %2 fps is arriving"_s.arg(decoded, 0, 'f', 0).arg(target) : u"Not every frame is arriving"_s)
                + u", so the game, the rig or your connection may be slow"_s;
        case Shortfall::Dropping:
            return u"This computer shows %1 of %2 fps, so try a lower resolution or frame rate"_s.arg(std::max(0.0, shown), 0, 'f', 0).arg(target);
        }
        return {};
    }

private:
    std::optional<double> m_since;
};

// The rig's own limit on one session. It repeats how long is left as it likes, so that is said once
// at each mark, and not at all with more than an hour to go.
struct SessionEnd {
    static int minutes(int seconds) { return (seconds + 59) / 60; }
    // The mark that has been reached, in minutes, or 0.
    static int mark(int seconds)
    {
        if (seconds <= 0) return 0;
        int out = 0;
        for (const int m : {60, 30, 15, 10, 5, 2, 1}) if (minutes(seconds) <= m) out = m;
        return out;
    }
};

// How long since anyone touched anything, and when that ends the session.
class IdleClock {
public:
    static constexpr double Warning = 120;
    IdleClock(int minutes = 0, double now = 0) : m_limit(std::max(0, minutes) * 60.0), m_last(now) {}
    bool on() const { return m_limit > 0; }
    int minutes() const { return int(m_limit / 60); }
    void touched(double now) { m_last = std::max(m_last, now); }
    double left(double now) const { return std::max(0.0, m_limit - (now - m_last)); }
    bool warning(double now) const { return on() && left(now) <= Warning && left(now) > 0; }
    bool expired(double now) const { return on() && left(now) <= 0; }

private:
    double m_limit, m_last;
};

} // namespace kumori
