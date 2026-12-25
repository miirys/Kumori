#pragma once

#include <algorithm>

namespace kumori {

// Decides how much sound is kept in hand for packets that come late. It takes more the moment a
// packet was nearly too late, gives it back slowly after half a minute without trouble, and gets
// there by playing a hair faster or slower rather than by cutting anything out.
class SoundCushion {
public:
    enum class Do { Nothing, Fill, StartOver };

    double target() const { return m_target; } // seconds
    float ratio() const { return m_ratio; }
    int gaps() const { return m_gaps; }

    // Call with what is in hand before a packet goes in. Afterwards there is always at least that
    // packet, and a cushion that ran out would look like one that did its work.
    Do before(double queued, double sinceLast)
    {
        if (queued < 0.001) {
            // A rig that sent nothing for a while was silent, not late.
            if (sinceLast < 0.5) {
                m_target = std::min(Most, m_target + 0.010);
                ++m_gaps;
            }
            m_calm = 0;
            restart();
            return Do::Fill;
        }
        // After a long stall there is a heap of old sound. Nobody wants to hear it late.
        if (queued > m_target + 0.200) {
            restart();
            return Do::StartOver;
        }
        m_lowest = std::min(m_lowest, queued);
        m_sum += queued;
        ++m_count;
        return Do::Nothing;
    }

    // Call after a packet of this many seconds went in.
    void after(double length)
    {
        if (m_count == 0 || (m_time += length) < 0.5) return;
        if (m_lowest < 0.005) {
            m_target = std::min(Most, m_target + 0.005);
            m_calm = 0;
        } else if (++m_calm > 60 && m_lowest > 0.012) {
            m_target = std::max(Least, m_target - 0.0005);
        }
        // The change of speed stays below what an ear takes for a change of pitch.
        const double extra = m_sum / m_count - m_target;
        if (extra > 0.040) m_ratio = 1.012f;
        else if (extra > 0.010) m_ratio = 1.005f;
        else if (extra < -0.025) m_ratio = 0.988f;
        else if (extra < -0.007) m_ratio = 0.995f;
        else if ((m_ratio > 1) == (extra < 0.002)) m_ratio = 1;
        restart();
    }

private:
    static constexpr double Least = 0.015, Most = 0.100;

    void restart()
    {
        m_lowest = 1;
        m_sum = m_time = 0;
        m_count = 0;
    }

    double m_target = 0.020;
    double m_lowest = 1, m_sum = 0, m_time = 0;
    int m_count = 0, m_calm = 0, m_gaps = 0;
    float m_ratio = 1;
};

} // namespace kumori
