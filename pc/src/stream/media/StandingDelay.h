#pragma once

#include "LateLook.h"

#include <algorithm>
#include <chrono>

namespace kumori {

// Finds a delay that stays. Where pictures come about as often as the display shows them, one frame
// too many is enough: the next picture waits a refresh for that frame to leave, the one after it
// waits for this one, and so on for as long as the game keeps its rate. The queue in PictureFeed is
// empty all the while, because the waiting is done when the window hands a drawn frame over. One
// picture left out takes the delay away for good.
class StandingDelay {
public:
    using Clock = std::chrono::steady_clock;
    // A burst is over sooner than this, and a picture that waited once is not a delay that stays.
    static constexpr std::chrono::milliseconds Patience{1000};
    // Where it comes back soon, each skip has to be earned by twice the time.
    static constexpr std::chrono::seconds Soon{20}, Longest{30};

    // One picture was handed over. `waited` is how many milliseconds the one before kept it, `age` how
    // many have gone by since it was decoded. True when the next one is best left out.
    bool handed(double waited, double age, double refreshMs, Clock::time_point now = Clock::now())
    {
        // After the skip pictures come as long before the display needs them as they wait now. With no
        // room to be uneven in, they would be late again at once. And nothing waits longer than a
        // refresh for its turn, unless the window is covered or the desktop busy.
        const bool waits = refreshMs > 0 && waited >= spareMs(refreshMs) && waited < refreshMs * 1.5;
        if (m_checking && ++m_since == 3) {
            // What a skip saves is known. Where it saves nothing time after time, the wait has another reason.
            m_checking = false;
            m_vain = age > m_before - std::min(refreshMs, m_before) / 2 ? m_vain + 1 : 0;
        }
        if (!waits) {
            m_from = {};
            m_free = true;
            return false;
        }
        if (m_vain >= 3) return false;
        if (m_from == Clock::time_point{}) {
            m_from = now;
            m_sum = m_count = 0;
        }
        m_sum += age;
        ++m_count;
        if (now - m_from < m_patience) return false;
        // The first after a skip or a break has to wait its time again, the second one twice that.
        m_patience = now - m_skipped < Soon && m_free ? std::min<Clock::duration>(m_patience * 2, Longest) : Clock::duration(Patience);
        m_skipped = now;
        m_from = {};
        m_free = false;
        m_checking = true;
        m_since = 0;
        m_before = m_sum / m_count;
        return true;
    }
    // A frame without a picture went out in between, so what waits now says nothing.
    void interrupted() { m_from = {}; }
    // What the last skip was for: how long the pictures had waited, in milliseconds.
    double before() const { return m_before; }

private:
    Clock::time_point m_from{}, m_skipped{};
    Clock::duration m_patience = Patience;
    double m_sum = 0, m_before = 0;
    int m_count = 0, m_since = 0, m_vain = 0;
    bool m_free = false; // pictures went out at once since the last skip
    bool m_checking = false;
};

} // namespace kumori
