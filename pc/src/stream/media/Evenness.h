#pragma once

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>

namespace kumori {

// How evenly pictures follow each other. The number of pictures in a second hides a hitch: 119 of
// them can be 119 even steps, or a pause and a rush.
class Evenness {
public:
    using Clock = std::chrono::steady_clock;
    struct Report {
        int late = 0;         // steps at least half as long again as they should be
        double longestMs = 0; // the longest step
    };

    void setFps(double fps) { m_step = fps > 0 ? 1000 / fps : 0; }
    void picture(Clock::time_point now)
    {
        if (m_last) {
            const double ms = std::chrono::duration<double, std::milli>(now - *m_last).count();
            m_report.longestMs = std::max(m_report.longestMs, ms);
            if (m_step > 0 && ms >= m_step * 1.5) ++m_report.late;
        }
        m_last = now;
    }
    // What has happened since this was last asked.
    Report take() { return std::exchange(m_report, {}); }
    void reset()
    {
        m_last.reset();
        m_report = {};
    }

private:
    double m_step = 0;
    std::optional<Clock::time_point> m_last;
    Report m_report;
};

} // namespace kumori
