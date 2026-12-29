#pragma once

#include <algorithm>

namespace kumori {

// How long before the display needs it a frame should be done, in milliseconds. Pictures come unevenly
// and a frame can take longer than the last one did, and one that comes too late is seen.
inline double spareMs(double refreshMs) { return std::max(3.0, refreshMs / 3); }

// For a stream that brings more pictures than the display can show. A frame is drawn as soon as the
// one before it has left, and then it waits for the display while newer pictures come in. Looking for
// the newest one later in that time shows it sooner. How late that can be is learned from how long
// finished frames still had to wait, which has what the drawing takes in it already.
class LateLook {
public:
    // Milliseconds after the last frame has left at which to take the picture for the next one.
    double at() const { return m_at; }

    // A frame was handed over and had `waited` for the one before it, in milliseconds.
    void handed(double waited, double refreshMs)
    {
        const double spare = spareMs(refreshMs);
        if (refreshMs <= 0 || waited > refreshMs * 1.5) return reset(); // covered, or a busy desktop
        if (waited < spare / 2) {
            // That was close. Back at once, and longer before the next try.
            if (m_at > 0) m_calm = std::min(m_calm * 4, 1200);
            m_at = std::max(0.0, m_at - spare);
            m_least = 1000;
            m_count = 0;
            return;
        }
        m_least = std::min(m_least, waited);
        if (++m_count < m_calm) return;
        m_at = std::clamp(m_at + (m_least - spare) / 2, 0.0, std::max(0.0, refreshMs - spare));
        m_least = 1000;
        m_count = 0;
    }
    void reset() { *this = {}; }

private:
    double m_at = 0, m_least = 1000;
    int m_count = 0, m_calm = 12;
};

} // namespace kumori
