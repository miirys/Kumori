#pragma once

#include <algorithm>
#include <chrono>
#include <optional>
#include <utility>
#include <vector>

namespace kumori {

// A run of measured times, told by its middle and by what only one in twenty exceeds.
class Spread {
public:
    struct Report {
        double middle = 0, high = 0;
    };

    void add(double ms) { if (m_all.size() < 8192) m_all.push_back(float(ms)); }
    Report take()
    {
        if (m_all.empty()) return {};
        std::ranges::sort(m_all);
        const Report r{m_all[m_all.size() / 2], m_all[m_all.size() * 95 / 100]};
        m_all.clear();
        return r;
    }

private:
    std::vector<float> m_all;
};

// How evenly pictures follow each other. The number of pictures in a second hides a hitch: 119 of
// them can be 119 even steps, or a pause and a rush.
class Evenness {
public:
    using Clock = std::chrono::steady_clock;
    struct Report {
        int late = 0;         // steps at least half as long again as they usually are
        double longestMs = 0; // the longest step
    };

    double usualMs() const { return m_usual > 0 ? m_usual : m_step; }
    void setFps(double fps) { m_step = fps > 0 ? 1000 / fps : 0; }
    void picture(Clock::time_point now)
    {
        if (m_last) {
            const double ms = std::chrono::duration<double, std::milli>(now - *m_last).count();
            m_report.longestMs = std::max(m_report.longestMs, ms);
            // A game can run slower than was asked for and still be even.
            if (m_step > 0 && ms >= std::max(m_step, m_usual) * 1.5) ++m_report.late;
            m_usual = m_usual > 0 ? m_usual * 0.95 + std::min(ms, m_usual * 2) * 0.05 : ms;
        }
        m_last = now;
    }
    // What has happened since this was last asked.
    Report take() { return std::exchange(m_report, {}); }
    // The step to the next picture is not one of them.
    void pause() { m_last.reset(); }
    void reset()
    {
        m_last.reset();
        m_usual = 0;
        m_report = {};
    }

private:
    double m_step = 0, m_usual = 0;
    std::optional<Clock::time_point> m_last;
    Report m_report;
};

} // namespace kumori
