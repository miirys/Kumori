#pragma once

#include <QtGlobal>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <utility>

struct AVFrame;
extern "C" void av_frame_free(AVFrame**);

namespace kumori {

struct FreeFrame {
    void operator()(AVFrame* f) const { av_frame_free(&f); }
};
using FramePtr = std::unique_ptr<AVFrame, FreeFrame>;

// Hands decoded pictures from the decoder to the window. It holds one: a picture that is not
// drawn before the next arrives is out of date, so the newest replaces it and nothing queues up.
class PictureFeed {
public:
    // Called from any thread when there is a picture to draw.
    void setWake(std::function<void()> wake)
    {
        std::scoped_lock hold(m_lock);
        m_wake = std::move(wake);
    }
    // Called once, from the render thread, when the first picture of a stream is on screen.
    void setFirst(std::function<void()> first)
    {
        std::scoped_lock hold(m_lock);
        m_first = std::move(first);
    }

    void offer(FramePtr frame)
    {
        std::scoped_lock hold(m_lock);
        if (m_next) ++m_dropped;
        m_next = std::move(frame);
        if (m_wake) m_wake();
    }

    FramePtr take()
    {
        std::scoped_lock hold(m_lock);
        return std::move(m_next);
    }

    void shown()
    {
        std::function<void()> first;
        {
            std::scoped_lock hold(m_lock);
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
        m_next.reset();
        m_presented = m_dropped = 0;
        ++m_generation;
        if (m_wake) m_wake();
    }

    qint64 presented() const { return m_presented.load(); }
    qint64 dropped() const { return m_dropped.load(); }
    // Changes when a new stream starts, so the window forgets the old picture.
    int generation() const { return m_generation.load(); }

private:
    mutable std::mutex m_lock;
    FramePtr m_next;
    std::function<void()> m_wake, m_first;
    std::atomic<qint64> m_presented{0}, m_dropped{0};
    std::atomic<int> m_generation{0}, m_refused{0};
};

} // namespace kumori
