#pragma once

#include "Evenness.h"

#include <QtGlobal>

#include <atomic>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

struct AVFrame;
extern "C" void av_frame_free(AVFrame**);

namespace kumori {

struct FreeFrame {
    void operator()(AVFrame* f) const { av_frame_free(&f); }
};
using FramePtr = std::unique_ptr<AVFrame, FreeFrame>;

// Hands decoded pictures from the decoder to the window. When the display refreshes at least as
// often as the stream, two pictures that land in one refresh are shown one after the other, because
// dropping the first makes the game stutter. That can hold a picture back by one refresh, and only
// for as long as pictures keep coming in pairs. On a slower display the newest one wins.
class PictureFeed {
public:
    using Clock = std::chrono::steady_clock;
    // A window that leaves pictures lying for this long is covered or minimised, not slow.
    static constexpr std::chrono::milliseconds Unseen{500};
    // For this long nothing was drawn at all, as on the way to another desktop and back.
    static constexpr std::chrono::milliseconds Held{60};
    // The desktop is busy for about this long after the player comes back.
    static constexpr std::chrono::milliseconds Settling{1500};

    // `wake` is called from any thread when there is a picture to draw, `tell` when the item that
    // shows them has something to catch up on.
    void setWake(std::function<void()> wake, std::function<void()> tell = {})
    {
        std::scoped_lock hold(m_lock);
        m_wake = std::move(wake);
        m_tell = std::move(tell);
    }
    void tell()
    {
        std::scoped_lock hold(m_lock);
        if (m_tell) m_tell();
    }
    // Called once, from the render thread, when the first picture of a stream is on screen.
    void setFirst(std::function<void()> first)
    {
        std::scoped_lock hold(m_lock);
        m_first = std::move(first);
    }
    void setPace(double streamFps, double displayHz)
    {
        std::scoped_lock hold(m_lock);
        m_deep = displayHz > streamFps * 0.97 ? 2 : 1;
        m_patience = int(displayHz / 3);
        m_came.setFps(streamFps);
        m_drawn.setFps(streamFps);
    }

    // The player went to another window, or came back.
    void setAway(bool on, Clock::time_point now = Clock::now())
    {
        std::scoped_lock hold(m_lock);
        m_away = on;
        m_unseen = true;
        if (!on) m_backAt = now;
    }

    // How far apart pictures usually come, in milliseconds.
    double stepMs() const
    {
        std::scoped_lock hold(m_lock);
        return m_came.usualMs();
    }

    // `came` is when the picture's first packet did, where that is known.
    void offer(FramePtr frame, Clock::time_point came = {}, Clock::time_point now = Clock::now())
    {
        std::scoped_lock hold(m_lock);
        if (!m_lyingSince) m_lyingSince = now;
        m_waiting.push_back({std::move(frame), came, now});
        while (int(m_waiting.size()) > m_deep) {
            m_waiting.pop_front();
            ++m_passed;
        }
        m_came.picture(Evenness::Clock::now());
        if (m_wake) m_wake();
    }

    // The picture for this refresh. `more` says another is ready for the next.
    FramePtr take(bool& more, Clock::time_point now = Clock::now())
    {
        std::scoped_lock hold(m_lock);
        more = false;
        if (m_waiting.empty()) return {};
        const auto lay = now - m_lyingSince.value_or(now);
        // After a hold the newest goes up at once, instead of all of them one refresh late.
        const bool held = lay >= Held;
        // Where some had to give way already, the window is behind, and showing the rest in turn would
        // keep it a picture late.
        for (const bool behind = m_passed > 0; (held || behind) && m_waiting.size() > 1; ++m_passed) m_waiting.pop_front();
        // Pictures nobody could have seen were not dropped.
        // Nor were those held up by the switch itself. What is skipped once they are back counts.
        const bool unseen = lay >= Unseen || (held && m_unseen);
        if (!unseen) m_dropped += m_passed;
        else m_drawn.pause();
        if (lay >= Unseen) m_backAt = now;
        m_unseen = m_away;
        m_passed = 0;
        Waiting next = std::move(m_waiting.front());
        m_waiting.pop_front();
        // One that is always left over is a standing delay, not a pair. Skip ahead once.
        if (m_waiting.empty()) m_left = 0;
        else if (++m_left >= m_patience) {
            m_left = 0;
            ++m_dropped;
            next = std::move(m_waiting.front());
            m_waiting.pop_front();
        }
        more = !m_waiting.empty();
        if (more) m_lyingSince = now;
        else m_lyingSince.reset();
        // How long it lay through a hold says nothing about drawing. The rig hears of these waits,
        // the last one over and over while the window is away, and slows the game down for a long one.
        m_taken = held ? Waiting{} : Waiting{{}, next.came, next.offered};
        return std::move(next.frame);
    }

    // False while the window is not being drawn.
    bool seen(Clock::time_point now = Clock::now()) const
    {
        std::scoped_lock hold(m_lock);
        return now - m_lyingSince.value_or(now) < Unseen;
    }

    void shown()
    {
        std::function<void()> first;
        {
            std::scoped_lock hold(m_lock);
            const auto now = Clock::now();
            if (const double step = m_drawn.picture(now); step > 0) m_trace.step(now, step);
            const auto ms = [now](Clock::time_point since) { return std::chrono::duration<double, std::milli>(now - since).count(); };
            if (m_taken.offered != Clock::time_point{}) {
                const double waited = ms(m_taken.offered);
                m_waits.add(waited);
                // The rig paces the game by this one, and must not slow it down for a busy desktop.
                if (!m_away && now - m_backAt >= Settling) m_waitMs = m_waitMs.load() * 0.7 + waited * 0.3;
            }
            if (m_taken.came != Clock::time_point{}) {
                const double age = ms(m_taken.came);
                m_ages.add(age);
                m_ageMs = m_ageMs < 0 ? age : m_ageMs * 0.95 + age * 0.05;
            }
            m_taken = {};
            if (m_presented++ == 0) first = std::exchange(m_first, nullptr);
        }
        if (first) first();
    }

    // The picture could not be drawn on this machine's graphics driver. The decoder asks before
    // each frame and moves on to its next way of working.
    void refuse() { m_refused.fetch_add(1); }
    int refusals() const { return m_refused.load(); }

    void reset()
    {
        std::scoped_lock hold(m_lock);
        m_waiting.clear();
        m_left = m_passed = 0;
        m_lyingSince.reset();
        m_presented = m_dropped = 0;
        m_came.reset();
        m_drawn.reset();
        m_waits = m_ages = {};
        m_waitMs = 0;
        m_ageMs = -1;
        m_trace = {};
        m_taken = {};
        ++m_generation;
        if (m_wake) m_wake();
    }

    qint64 presented() const { return m_presented.load(); }
    qint64 dropped() const { return m_dropped.load(); }
    // How evenly pictures came from the decoder and went to the window since this was last asked.
    std::pair<Evenness::Report, Evenness::Report> evenness()
    {
        std::scoped_lock hold(m_lock);
        return {m_came.take(), m_drawn.take()};
    }
    // Milliseconds from the decoder to the drawing, over the last few pictures.
    double waitMs() const { return m_waitMs.load(); }
    // The same since this was last asked, and from a picture's first packet to its drawing.
    std::pair<Spread::Report, Spread::Report> waits()
    {
        std::scoped_lock hold(m_lock);
        return {m_waits.take(), m_ages.take()};
    }
    // The same from a picture's first packet, or -1 where nobody said when that came.
    double ageMs() const
    {
        std::scoped_lock hold(m_lock);
        return m_ageMs;
    }
    // How long each picture took to follow the one before, lately, and how long it should.
    std::pair<Trace, double> pace(Clock::time_point now = Clock::now())
    {
        std::scoped_lock hold(m_lock);
        m_trace.advance(now);
        return {m_trace, m_drawn.askedMs()};
    }
    // Changes when a new stream starts, so the window forgets the old picture.
    int generation() const { return m_generation.load(); }

private:
    mutable std::mutex m_lock;
    struct Waiting {
        FramePtr frame;
        Clock::time_point came{}, offered{};
    };
    std::deque<Waiting> m_waiting;
    Waiting m_taken; // when the picture being drawn came; not the picture
    Spread m_waits, m_ages;
    std::atomic<double> m_waitMs{0};
    int m_deep = 1, m_patience = 20, m_left = 0;
    bool m_away = false, m_unseen = false; // `m_unseen` until the first picture after coming back
    Clock::time_point m_backAt{};
    int m_passed = 0; // pictures that gave way to newer ones since the last was taken
    std::optional<Clock::time_point> m_lyingSince;
    std::function<void()> m_wake, m_tell, m_first;
    std::atomic<qint64> m_presented{0}, m_dropped{0};
    std::atomic<int> m_generation{0}, m_refused{0};
    double m_ageMs = -1;
    Evenness m_came, m_drawn;
    Trace m_trace;
};

} // namespace kumori
