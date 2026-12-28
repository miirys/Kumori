#pragma once

#include <algorithm>
#include <array>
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
    double askedMs() const { return m_step; }
    void setFps(double fps) { m_step = fps > 0 ? 1000 / fps : 0; }
    // Gives the step to this one in milliseconds, or 0 where there was none before it.
    double picture(Clock::time_point now)
    {
        double ms = 0;
        if (m_last) {
            ms = std::chrono::duration<double, std::milli>(now - *m_last).count();
            m_report.longestMs = std::max(m_report.longestMs, ms);
            // A game can run slower than was asked for and still be even.
            if (m_step > 0 && ms >= std::max(m_step, m_usual) * 1.5) ++m_report.late;
            m_usual = m_usual > 0 ? m_usual * 0.95 + std::min(ms, m_usual * 2) * 0.05 : ms;
        }
        m_last = now;
        return ms;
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

// The longest step in each quarter of a second, over the last twelve seconds.
class Trace {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr int Bars = 48;
    static constexpr std::chrono::milliseconds Span{250};

    void step(Clock::time_point now, double ms)
    {
        advance(now);
        // A long one was going on in all of the time it took.
        const int over = std::min(Bars - 1, int(ms / double(Span.count())));
        for (int i = 0; i <= over; ++i) m_bars[std::size_t(Bars - 1 - i)] = std::max(m_bars[std::size_t(Bars - 1 - i)], float(ms));
    }
    void advance(Clock::time_point now)
    {
        if (now - m_from >= Span * Bars) m_bars = {}, m_from = now;
        for (; now - m_from >= Span; m_from += Span) {
            std::ranges::rotate(m_bars, m_bars.begin() + 1);
            m_bars.back() = 0;
        }
    }
    // The oldest first, 0 where nothing was drawn.
    const std::array<float, Bars>& bars() const { return m_bars; }
    double longest() const { return *std::ranges::max_element(m_bars); }

private:
    std::array<float, Bars> m_bars{};
    Clock::time_point m_from{};
};

} // namespace kumori
