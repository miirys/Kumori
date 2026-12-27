#pragma once

#include "stream/Engine.h"
#include "stream/InputLink.h"
#include "stream/media/VideoDecoder.h"
#include "stream/nvst/Bundle.h"
#include "stream/nvst/VideoPort.h"

#include <set>

namespace kumori {

// One native stream while it runs: its two sockets, its decoder, and everything Kumori tells the
// rig about how the stream is arriving, which the rig uses to choose how much to send. Taking it
// down waits for its threads, so that is not for the interface's thread.
class NvstRun {
public:
    // What the engine hears. Called on the stream's threads.
    struct Events {
        std::function<void(int version)> inputVersion; // the rig reads input from here on
        std::function<void(InputLink::CursorSource source, View payload)> cursor;
        std::function<void(View payload)> rumble;
        std::function<void(int seconds)> timeLeft;
        std::function<void(std::uint32_t why)> ended;
        std::function<void(const char* why)> failed;
    };

    NvstRun(const EngineConfig& c, Codec codec, Events events);
    ~NvstRun();

    bool open() { return m_video.open() && m_bundle.open(); }
    const char* start(const NvstDeal& deal);

    // The rig has been told to play. Nothing is said on the control channel before that.
    void played() { m_played = true; }

    VideoPort& video() { return m_video; }
    Bundle& bundle() { return m_bundle; }
    const VideoDecoder& decoder() const { return *m_decoder; }
    qint64 pictures() const { return m_pictures; }
    std::uint64_t micros() const { return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - m_began).count()); }
    void askForKeyframe();

private:
    using Clock = std::chrono::steady_clock;

    void greet();
    const bool m_early; // ask for a picture right away
    void heard(std::uint16_t code, View payload);
    void wakeInput();
    void noteCommand(std::uint16_t code, View payload);
    void decoded(const VideoDecoder::Stamp& stamp);
    void reportPacing();
    void tick();
    void askAgain(const std::vector<std::uint16_t>& missing);

    const std::shared_ptr<PictureFeed> m_feed;
    const int m_speakers;
    const bool m_finerHud;
    bool m_pointerChanged = false;
    const Events m_events;
    const Clock::time_point m_began = Clock::now();

    std::mutex m_keyLock;
    Clock::time_point m_keyAt{};
    std::atomic<std::uint32_t> m_pictures{0};
    struct Run {
        std::uint32_t newest, count;
    };
    std::atomic<Run> m_decoded{Run{0, 0}};
    std::atomic<bool> m_played{false};

    // The bundle's thread.
    int m_version = 0;
    bool m_awake = false, m_greeted = false;
    std::set<std::uint16_t> m_met;
    int m_outcomes = 0;
    Clock::time_point m_qosFrom{}, m_qosAt{}, m_pingAt{}, m_talkAt{}, m_toldAt{};
    std::uint32_t m_qosCount = 0, m_reported = 0;
    std::uint32_t m_paced = 0; // the last picture the rig has a pacing report of
    qint64 m_lastBytes = 0, m_lastPackets = 0, m_lastLost = 0;
    Clock::time_point m_lastQos{};

    VideoPort m_video;
    Bundle m_bundle;
    std::unique_ptr<VideoDecoder> m_decoder;
};

} // namespace kumori
