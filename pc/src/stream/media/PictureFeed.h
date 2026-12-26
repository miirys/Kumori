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

    void offer(FramePtr frame, Clock::time_point now = Clock::now())
    {
        std::scoped_lock hold(m_lock);
        if (!m_lyingSince) m_lyingSince = now;
        m_waiting.push_back(std::move(frame));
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
        // Pictures nobody could have seen were not dropped.
        if (now - m_lyingSince.value_or(now) < Unseen) m_dropped += m_passed;
        m_passed = 0;
        FramePtr next = std::move(m_waiting.front());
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
        return next;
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
            m_drawn.picture(Evenness::Clock::now());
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
    // Changes when a new stream starts, so the window forgets the old picture.
    int generation() const { return m_generation.load(); }

private:
    mutable std::mutex m_lock;
    std::deque<FramePtr> m_waiting;
    int m_deep = 1, m_patience = 20, m_left = 0;
    int m_passed = 0; // pictures that gave way to newer ones since the last was taken
    std::optional<Clock::time_point> m_lyingSince;
    std::function<void()> m_wake, m_tell, m_first;
    std::atomic<qint64> m_presented{0}, m_dropped{0};
    std::atomic<int> m_generation{0}, m_refused{0};
    Evenness m_came, m_drawn;
};

} // namespace kumori
