#pragma once

#include "stream/Bytes.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <tuple>

struct AVBufferRef;
struct AVCodecContext;
struct AVPacket;

namespace kumori {

struct AccessUnit {
    Bytes data;
    bool key = false;
    std::uint32_t frame = 0; // the rig's own number for it, on the native route
    std::chrono::steady_clock::time_point came{}; // its first packet, on the native route
};

// Turns compressed pictures into ones that can be drawn, on a thread of its own. It starts with the
// fastest way this computer has and quietly moves to the next when one fails.
class VideoDecoder {
public:
    struct Counters {
        qint64 decoded = 0, failed = 0;
        double milliseconds = -1; // for the last picture
        QSize size;
        int bits = 0;
        bool hdr = false;
        QString way;
    };

    VideoDecoder(Codec codec, QSize size, std::shared_ptr<PictureFeed> feed);
    ~VideoDecoder();

    void submit(AccessUnit unit);
    Counters counters() const;

    // The picture is broken and only a fresh one will mend it. Called on the decoder's thread.
    std::function<void()> onKeyframeNeeded;
    struct Stamp {
        std::uint32_t frame = 0, bytes = 0;
        std::chrono::steady_clock::time_point came{}, started{};
    };
    std::function<void(const Stamp&)> onDecoded;

private:
    void run();
    bool open();
    void shut();
    void nextWay();
    bool decode(const AccessUnit& unit);
    bool deliver(FramePtr frame, std::chrono::steady_clock::time_point came);
    bool inPlace() const;
    enum class Device { Fine, Changed, Gone };
    Device deviceState() const;

    const Codec m_codec;
    const QSize m_size;
    std::shared_ptr<PictureFeed> m_feed;
    std::vector<hardware::Way> m_ways;
    std::size_t m_way = 0;
    bool m_copy = false;  // the driver would not share its pictures, so they are read back
    bool m_apart = false; // Direct3D: decoded into textures of their own, not ones to draw from
    bool m_unwanted = false; // the window refused a picture that this way has no other form of
    int m_refusals = 0, m_errors = 0, m_silent = 0;
    void* m_device = nullptr; // on Windows, the one pictures are decoded on; only compared
    bool m_needKey = true;
    std::tuple<int, int, int, int, int> m_look{-1, -1, -1, -1, -1}; // how the colours are written, for the log

    AVCodecContext* m_context = nullptr;
    AVPacket* m_packet = nullptr;
    std::deque<Stamp> m_waiting;

    mutable std::mutex m_lock;
    std::condition_variable m_more;
    std::deque<AccessUnit> m_queue;
    bool m_quit = false;
    Counters m_counters;
    std::thread m_thread;
};

} // namespace kumori
