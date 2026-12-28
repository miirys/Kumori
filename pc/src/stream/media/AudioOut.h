#pragma once

#include "stream/Bytes.h"
#include "stream/media/SoundCushion.h"

#include <QString>

#include <array>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

struct SDL_AudioStream;
struct OpusMSDecoder;

namespace kumori {

// The sound system, set up once for all that plays something.
bool audioReady();

// How the rig's Opus streams make up the speakers.
struct AudioLayout {
    int channels = 2, streams = 1, coupled = 1;
    std::array<std::uint8_t, 8> mapping{0, 1, 0, 0, 0, 0, 0, 0};
};
// The same streams, with the speakers in the order sound devices here take them.
AudioLayout inSpeakerOrder(AudioLayout layout);

// Decodes the game's sound and plays it with as little waiting as the network allows. When packets
// come unevenly it keeps a little more in hand, and it gives the time back by playing a hair faster
// rather than by cutting anything out.
class AudioOut {
public:
    AudioOut(const AudioLayout& layout, float volume);
    ~AudioOut();

    // One packet, in the order it arrived. Lost ones are filled in.
    void push(std::uint16_t sequence, View payload);
    void setVolume(float volume);

    int channels() const { return m_layout.channels; }

    // How many speakers the default output has.
    static int deviceChannels();

private:
    bool open();
    void decode(View payload, bool rescue);
    double inHand() const;
    void fill();

    const AudioLayout m_layout;
    std::mutex m_lock;
    std::condition_variable m_wake;
    std::thread m_retry;
    bool m_quit = false;
    float m_volume;
    OpusMSDecoder* m_decoder = nullptr;
    SDL_AudioStream* m_stream = nullptr;
    std::vector<float> m_samples;
    int m_frame = 480; // samples in the last packet
    std::optional<std::uint16_t> m_last;
    std::chrono::steady_clock::time_point m_lastAt;
    SoundCushion m_cushion;
    int m_fade = 0; // samples left of a soft start
    float m_ratio = 1;
};

} // namespace kumori
