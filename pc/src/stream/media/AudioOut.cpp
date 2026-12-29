#include "stream/media/AudioOut.h"

#include <SDL3/SDL.h>
#include <opus_multistream.h>

#include <algorithm>

namespace kumori {

static constexpr int Rate = 48000, LongestPacket = 5760, SoftStart = 240;

AudioLayout inSpeakerOrder(AudioLayout l)
{
    // The rig codes the left and right pairs first, then the centre and the deep one.
    if (l.channels == 6 && l.streams == 4 && l.coupled == 2) l.mapping = {0, 4, 1, 5, 2, 3};
    if (l.channels == 8 && l.streams == 5 && l.coupled == 3) l.mapping = {0, 6, 1, 7, 2, 3, 4, 5};
    return l;
}

bool audioReady()
{
    static std::mutex lock;
    static bool ready = false;
    std::scoped_lock hold(lock);
    if (!ready) {
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "game");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_APP_ICON_NAME, "app.kumori.KumoriPreview");
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetAppMetadata("Kumori", nullptr, "app.kumori.KumoriPreview");
        ready = SDL_InitSubSystem(SDL_INIT_AUDIO);
    }
    return ready;
}

int AudioOut::deviceChannels()
{
    SDL_AudioSpec spec{};
    if (!audioReady() || !SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr)) return 2;
    return spec.channels >= 8 ? 8 : spec.channels >= 6 ? 6 : 2;
}

AudioOut::AudioOut(const AudioLayout& layout, float volume) : m_layout(layout), m_volume(volume), m_samples(std::size_t(LongestPacket) * layout.channels)
{
    int error = 0;
    m_decoder = opus_multistream_decoder_create(Rate, layout.channels, layout.streams, layout.coupled, layout.mapping.data(), &error);
    if (!m_decoder || open()) return;
    qWarning("no sound: %s", SDL_GetError());
    // A device may appear after play starts. Opening it must not hold up incoming packets.
    m_retry = std::thread([this] {
        std::unique_lock hold(m_lock);
        while (!m_wake.wait_for(hold, std::chrono::seconds(2), [this] { return m_quit; })) {
            hold.unlock();
            if (open()) return;
            hold.lock();
        }
    });
}

bool AudioOut::open()
{
    if (!audioReady()) return false;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, m_layout.channels, Rate};
    // The stream follows the desktop's default output by itself when that changes.
    auto* stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!stream) return false;
    if (!SDL_ResumeAudioStreamDevice(stream)) {
        SDL_DestroyAudioStream(stream);
        return false;
    }
    std::scoped_lock hold(m_lock);
    SDL_SetAudioStreamGain(stream, m_volume);
    m_stream = stream;
    return true;
}

AudioOut::~AudioOut()
{
    if (m_retry.joinable()) {
        {
            std::scoped_lock hold(m_lock);
            m_quit = true;
            m_wake.notify_one();
        }
        m_retry.join();
    }
    if (m_stream) SDL_DestroyAudioStream(m_stream);
    if (m_decoder) opus_multistream_decoder_destroy(m_decoder);
}

void AudioOut::setVolume(float volume)
{
    std::scoped_lock hold(m_lock);
    m_volume = volume;
    if (m_stream) SDL_SetAudioStreamGain(m_stream, volume);
}

void AudioOut::decode(View payload, bool rescue)
{
    const int samples = opus_multistream_decode_float(m_decoder, payload.empty() ? nullptr : payload.data(), int(payload.size()), m_samples.data(),
                                                      payload.empty() || rescue ? m_frame : LongestPacket, rescue ? 1 : 0);
    if (samples <= 0) return;
    if (!rescue && !payload.empty()) m_frame = samples;
    // After a silence the sound comes in over a few milliseconds. Starting at full height clicks.
    for (int i = 0; i < samples && m_fade > 0; ++i, --m_fade) {
        const float loud = 1.f - float(m_fade) / SoftStart;
        for (int c = 0; c < m_layout.channels; ++c) m_samples[std::size_t(i * m_layout.channels + c)] *= loud;
    }
    SDL_PutAudioStreamData(m_stream, m_samples.data(), samples * m_layout.channels * int(sizeof(float)));
}

double AudioOut::inHand() const { return double(SDL_GetAudioStreamQueued(m_stream)) / double(std::size_t(Rate * m_layout.channels) * sizeof(float)); }

// Silence in front of the next packet, so that the one after it may be a little late.
void AudioOut::fill()
{
    const std::vector<float> nothing(std::size_t(m_cushion.target() * Rate) * std::size_t(m_layout.channels));
    SDL_PutAudioStreamData(m_stream, nothing.data(), int(nothing.size() * sizeof(float)));
    m_fade = SoftStart;
}

void AudioOut::push(std::uint16_t sequence, View payload)
{
    std::scoped_lock hold(m_lock);
    if (!m_decoder || !m_stream || payload.empty()) return;
    const auto now = std::chrono::steady_clock::now();
    if (m_last) {
        const auto ahead = std::int16_t(sequence - *m_last);
        if (ahead <= 0 && ahead > -200) return; // late or twice
        const auto what = m_cushion.before(inHand(), std::chrono::duration<double>(now - m_lastAt).count());
        if (what == SoundCushion::Do::StartOver) SDL_ClearAudioStream(m_stream);
        if (what != SoundCushion::Do::Nothing) fill();
        // A short gap is filled in, the last part of it from what the next packet remembers.
        if (ahead > 1 && ahead <= 6) {
            for (int i = 1; i < ahead - 1; ++i) decode({}, false);
            decode(payload, true);
        }
    } else {
        fill();
    }
    m_last = sequence;
    m_lastAt = now;
    decode(payload, false);
    m_cushion.after(double(m_frame) / Rate);
    if (m_cushion.ratio() != m_ratio) SDL_SetAudioStreamFrequencyRatio(m_stream, m_ratio = m_cushion.ratio());
}

} // namespace kumori
