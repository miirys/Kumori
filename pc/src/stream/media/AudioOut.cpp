#include "stream/media/AudioOut.h"

#include <SDL3/SDL.h>
#include <opus_multistream.h>

#include <algorithm>

namespace kumori {

static constexpr int Rate = 48000, LongestPacket = 5760;

AudioLayout inSpeakerOrder(AudioLayout l)
{
    // The rig codes the left and right pairs first, then the centre and the deep one.
    if (l.channels == 6 && l.streams == 4 && l.coupled == 2) l.mapping = {0, 4, 1, 5, 2, 3};
    if (l.channels == 8 && l.streams == 5 && l.coupled == 3) l.mapping = {0, 6, 1, 7, 2, 3, 4, 5};
    return l;
}

static bool audioReady()
{
    static const bool ready = [] {
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, "256");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "game");
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_APP_ICON_NAME, "app.kumori.Kumori");
        SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
        SDL_SetAppMetadata("Kumori", nullptr, "app.kumori.Kumori");
        return SDL_InitSubSystem(SDL_INIT_AUDIO);
    }();
    return ready;
}

int AudioOut::deviceChannels()
{
    SDL_AudioSpec spec{};
    if (!audioReady() || !SDL_GetAudioDeviceFormat(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr)) return 2;
    return spec.channels >= 8 ? 8 : spec.channels >= 6 ? 6 : 2;
}

AudioOut::AudioOut(const AudioLayout& layout, bool muted) : m_layout(layout), m_samples(std::size_t(LongestPacket) * layout.channels)
{
    int error = 0;
    m_decoder = opus_multistream_decoder_create(Rate, layout.channels, layout.streams, layout.coupled, layout.mapping.data(), &error);
    if (!m_decoder || !audioReady()) return;
    const SDL_AudioSpec spec{SDL_AUDIO_F32, layout.channels, Rate};
    // The stream follows the desktop's default output by itself when that changes.
    m_stream = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
    if (!m_stream) {
        qWarning("no sound: %s", SDL_GetError());
        return;
    }
    if (muted) SDL_SetAudioStreamGain(m_stream, 0);
    SDL_ResumeAudioStreamDevice(m_stream);
}

AudioOut::~AudioOut()
{
    if (m_stream) SDL_DestroyAudioStream(m_stream);
    if (m_decoder) opus_multistream_decoder_destroy(m_decoder);
}

void AudioOut::setMuted(bool muted)
{
    if (m_stream) SDL_SetAudioStreamGain(m_stream, muted ? 0.f : 1.f);
}

void AudioOut::decode(View payload, bool rescue)
{
    const int samples = opus_multistream_decode_float(m_decoder, payload.empty() ? nullptr : payload.data(), int(payload.size()), m_samples.data(),
                                                      payload.empty() || rescue ? m_frame : LongestPacket, rescue ? 1 : 0);
    if (samples <= 0) return;
    if (!rescue && !payload.empty()) m_frame = samples;
    SDL_PutAudioStreamData(m_stream, m_samples.data(), samples * m_layout.channels * int(sizeof(float)));
}

void AudioOut::push(std::uint16_t sequence, View payload)
{
    std::scoped_lock hold(m_lock);
    if (!m_decoder || !m_stream || payload.empty()) return;
    if (m_last) {
        const auto ahead = std::int16_t(sequence - *m_last);
        if (ahead <= 0 && ahead > -200) return; // late or twice
        // A short gap is filled in, the last part of it from what the next packet remembers.
        if (ahead > 1 && ahead <= 6) {
            for (int i = 1; i < ahead - 1; ++i) decode({}, false);
            decode(payload, true);
        }
    } else {
        // A cushion to begin with, so the first uneven packet does not click.
        std::fill(m_samples.begin(), m_samples.end(), 0.f);
        SDL_PutAudioStreamData(m_stream, m_samples.data(), int(m_target * Rate) * m_layout.channels * int(sizeof(float)));
    }
    m_last = sequence;
    decode(payload, false);
    steer();
}

void AudioOut::steer()
{
    const double queued = double(SDL_GetAudioStreamQueued(m_stream)) / (Rate * m_layout.channels * sizeof(float));
    m_lowest = std::min(m_lowest, queued);
    if (++m_sinceCheck * m_frame < Rate / 2) return;
    // Twice a second: the least that was in hand says how much of it is needed.
    if (m_lowest < 0.004) m_target = std::min(0.120, m_target + 0.010);
    else if (m_lowest > 0.020) m_target = std::max(0.015, m_target - 0.001);
    const double extra = queued - m_target;
    float ratio = extra > 0.200 ? 1.f : extra > 0.040 ? 1.03f : extra > 0.012 ? 1.008f : extra < -0.012 ? 0.994f : 1.f;
    // After a long stall there is a heap of old sound. Nobody wants to hear it late.
    if (extra > 0.200) SDL_ClearAudioStream(m_stream);
    if (ratio != m_ratio) SDL_SetAudioStreamFrequencyRatio(m_stream, m_ratio = ratio);
    m_lowest = 1;
    m_sinceCheck = 0;
}

} // namespace kumori
