#include "stream/media/AdPlayer.h"

#include "stream/media/AudioOut.h"
#include "stream/media/PictureFeed.h"

#include <SDL3/SDL.h>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <cmath>
#include <cstring>
#include <deque>
#include <memory>
#include <vector>

namespace kumori {

using Clock = std::chrono::steady_clock;

namespace {

struct Tape {
    const QByteArray& film;
    qint64 at = 0;

    static int read(void* self, std::uint8_t* to, int size)
    {
        auto& r = *static_cast<Tape*>(self);
        const auto n = std::min<qint64>(size, r.film.size() - r.at);
        if (n <= 0) return AVERROR_EOF;
        std::memcpy(to, r.film.constData() + r.at, std::size_t(n));
        r.at += n;
        return int(n);
    }
    static std::int64_t seek(void* self, std::int64_t to, int whence)
    {
        auto& r = *static_cast<Tape*>(self);
        if (whence & AVSEEK_SIZE) return r.film.size();
        const int from = whence & ~AVSEEK_FORCE;
        const qint64 at = from == SEEK_CUR ? r.at + to : from == SEEK_END ? r.film.size() + to : to;
        if (at < 0 || at > r.film.size()) return AVERROR(EINVAL);
        return r.at = at;
    }
};

struct FreePacket {
    void operator()(AVPacket* p) const { av_packet_free(&p); }
};
using PacketPtr = std::unique_ptr<AVPacket, FreePacket>;

// To RGB, for the formats a film like this comes in.
QImage drawn(const AVFrame& f)
{
    const bool pairs = f.format == AV_PIX_FMT_NV12;
    if (!pairs && f.format != AV_PIX_FMT_YUV420P && f.format != AV_PIX_FMT_YUVJ420P) return {};
    if (f.width < 2 || f.height < 2 || f.width > 3840 || f.height > 2160) return {};
    const bool full = f.format == AV_PIX_FMT_YUVJ420P || f.color_range == AVCOL_RANGE_JPEG;
    const bool old = f.colorspace == AVCOL_SPC_SMPTE170M || f.colorspace == AVCOL_SPC_BT470BG || (f.colorspace == AVCOL_SPC_UNSPECIFIED && f.height < 720);
    const double kr = old ? 0.299 : 0.2126, kb = old ? 0.114 : 0.0722, kg = 1 - kr - kb;
    const double y1 = full ? 1 : 255.0 / 219, c1 = full ? 1 : 255.0 / 224;
    const auto fixed = [](double v) { return int(std::lround(v * 65536)); };
    const int ky = fixed(y1), rv = fixed(2 * (1 - kr) * c1), bu = fixed(2 * (1 - kb) * c1), gu = fixed(2 * (1 - kb) * kb / kg * c1), gv = fixed(2 * (1 - kr) * kr / kg * c1);
    const int black = full ? 0 : 16;
    const auto byte = [](int v) { return std::uint32_t(std::clamp(v >> 16, 0, 255)); };
    QImage out(f.width, f.height, QImage::Format_RGB32);
    for (int y = 0; y < f.height; ++y) {
        auto* to = reinterpret_cast<std::uint32_t*>(out.scanLine(y));
        const auto* luma = f.data[0] + y * f.linesize[0];
        const auto* cb = f.data[1] + y / 2 * f.linesize[1];
        const auto* cr = pairs ? cb + 1 : f.data[2] + y / 2 * f.linesize[2];
        const int step = pairs ? 2 : 1;
        for (int x = 0; x < f.width; ++x) {
            const int l = (luma[x] - black) * ky + 32768, u = cb[x / 2 * step] - 128, v = cr[x / 2 * step] - 128;
            to[x] = 0xff000000u | byte(l + rv * v) << 16 | byte(l - gu * u - gv * v) << 8 | byte(l + bu * u);
        }
    }
    return out;
}

} // namespace

struct AdPlayer::Film {
    AVIOContext* io = nullptr;
    AVFormatContext* format = nullptr;
    AVCodecContext *video = nullptr, *audio = nullptr;
    double videoBase = 0, audioBase = 0; // seconds in one tick
    double length = 0; // of the picture
    std::deque<PacketPtr> pictures, sounds;
    FramePtr frame{av_frame_alloc()};
    SDL_AudioStream* out = nullptr;

    ~Film()
    {
        if (out) SDL_DestroyAudioStream(out);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        avformat_close_input(&format);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io);
    }

    AVCodecContext* decoder(int stream) const
    {
        const auto* from = format->streams[stream]->codecpar;
        const auto* codec = avcodec_find_decoder(from->codec_id);
        auto* c = codec ? avcodec_alloc_context3(codec) : nullptr;
        if (!c) return nullptr;
        c->thread_count = 2;
        if (avcodec_parameters_to_context(c, from) >= 0 && avcodec_open2(c, codec, nullptr) >= 0) return c;
        avcodec_free_context(&c);
        return nullptr;
    }

    bool open(Tape& tape)
    {
        constexpr int Block = 32768;
        auto* block = static_cast<unsigned char*>(av_malloc(Block));
        if (!block) return false;
        io = avio_alloc_context(block, Block, 0, &tape, &Tape::read, nullptr, &Tape::seek);
        if (!io) {
            av_free(block);
            return false;
        }
        format = avformat_alloc_context();
        if (!format) return false;
        format->pb = io;
        format->flags |= AVFMT_FLAG_CUSTOM_IO;
        if (avformat_open_input(&format, nullptr, nullptr, nullptr) < 0 || avformat_find_stream_info(format, nullptr) < 0) return false;
        const int v = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0), a = av_find_best_stream(format, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
        if (v < 0 || !(video = decoder(v))) return false;
        videoBase = av_q2d(format->streams[v]->time_base);
        if (format->streams[v]->duration > 0) length = double(format->streams[v]->duration) * videoBase;
        if (a >= 0 && (audio = decoder(a))) audioBase = av_q2d(format->streams[a]->time_base);
        // All of it is in memory already. Apart from each other, neither has to wait for the other.
        for (PacketPtr p(av_packet_alloc()); p && av_read_frame(format, p.get()) >= 0; p.reset(av_packet_alloc())) {
            if (p->stream_index == v) pictures.push_back(std::move(p));
            else if (audio && p->stream_index == a) sounds.push_back(std::move(p));
        }
        return !pictures.empty();
    }

    void listen()
    {
        if (!audio || !audioReady()) return;
        const int channels = std::min(audio->ch_layout.nb_channels, 2);
        const SDL_AudioSpec spec{SDL_AUDIO_F32, channels, audio->sample_rate};
        if (channels < 1 || audio->sample_rate < 8000) return;
        out = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!out) return;
        SDL_SetAudioStreamGain(out, 0);
        SDL_ResumeAudioStreamDevice(out);
    }

    // The sound up to here goes to the device.
    void sound(double to)
    {
        std::vector<float> samples;
        while (out && !sounds.empty() && double(sounds.front()->pts) * audioBase < to) {
            if (avcodec_send_packet(audio, sounds.front().get()) >= 0) {
                while (avcodec_receive_frame(audio, frame.get()) >= 0) {
                    if (frame->format != AV_SAMPLE_FMT_FLTP) continue;
                    const int channels = std::min(audio->ch_layout.nb_channels, 2);
                    samples.resize(std::size_t(frame->nb_samples * channels));
                    for (int c = 0; c < channels; ++c) {
                        const auto* from = reinterpret_cast<const float*>(frame->extended_data[c]);
                        for (int i = 0; i < frame->nb_samples; ++i) samples[std::size_t(i * channels + c)] = from[i];
                    }
                    SDL_PutAudioStreamData(out, samples.data(), int(samples.size() * sizeof(float)));
                }
            }
            sounds.pop_front();
        }
    }
};

AdPlayer::AdPlayer(QByteArray film, float volume, QObject* parent) : QObject(parent), m_film(std::move(film)), m_volume(volume)
{
    m_thread = std::thread([this] { run(); });
}

AdPlayer::~AdPlayer()
{
    {
        std::scoped_lock hold(m_lock);
        m_quit = true;
        m_wake.notify_all();
    }
    m_thread.join();
}

void AdPlayer::setPaused(bool on)
{
    std::scoped_lock hold(m_lock);
    if (on == m_paused) return;
    const auto now = Clock::now();
    if (on && m_since != Clock::time_point{}) m_before += std::chrono::duration<double>(now - m_since).count();
    if (!on && m_since != Clock::time_point{}) m_since = now;
    m_paused = on;
    m_wake.notify_all();
}

QImage AdPlayer::picture() const
{
    std::scoped_lock hold(m_lock);
    return m_picture;
}

double AdPlayer::played() { return m_since == Clock::time_point{} ? 0 : m_paused ? m_before : m_before + std::chrono::duration<double>(Clock::now() - m_since).count(); }

bool AdPlayer::until(double at, const Film& f)
{
    std::unique_lock hold(m_lock);
    while (!m_quit) {
        if (m_paused) {
            // The sound stops with the picture, and goes on with it.
            if (f.out) SDL_PauseAudioStreamDevice(f.out);
            m_wake.wait(hold, [this] { return m_quit || !m_paused; });
            if (f.out) SDL_ResumeAudioStreamDevice(f.out);
            continue;
        }
        const double left = at - played();
        if (left <= 0) return true;
        m_wake.wait_for(hold, std::chrono::duration<double>(left));
    }
    return false;
}

void AdPlayer::run()
{
    Film f;
    Tape tape{m_film};
    const bool good = f.open(tape) && play(f);
    std::unique_lock hold(m_lock);
    if (m_quit) return;
    hold.unlock();
    if (good) emit finished();
    else emit failed();
}

bool AdPlayer::play(Film& f)
{
    constexpr double Ahead = 0.4, Rise = 1.5;
    m_seconds = f.format->duration > 0 ? double(f.format->duration) / AV_TIME_BASE : 0;
    f.listen();
    double first = -1, end = 0;
    int shown = 0, broken = 0;
    const auto show = [&]() -> bool {
        const auto ticks = f.frame->best_effort_timestamp;
        const double pts = ticks == AV_NOPTS_VALUE ? end : double(ticks) * f.videoBase;
        if (first < 0) first = pts;
        const double at = pts - first;
        const QImage next = drawn(*f.frame);
        av_frame_unref(f.frame.get());
        if (next.isNull()) return ++broken < 5;
        f.sound(first + at + Ahead);
        if (shown == 0) {
            std::scoped_lock hold(m_lock);
            m_since = Clock::now();
        } else if (!until(at, f)) return false;
        if (f.out) SDL_SetAudioStreamGain(f.out, m_volume * float(std::min(1.0, at / Rise)));
        {
            std::scoped_lock hold(m_lock);
            if (m_quit) return false;
            m_picture = next;
        }
        m_position = at;
        end = at;
        if (shown++ == 0) emit started();
        emit pictureChanged();
        return true;
    };
    while (!f.pictures.empty()) {
        if (avcodec_send_packet(f.video, f.pictures.front().get()) < 0 && ++broken > 30) return false;
        f.pictures.pop_front();
        while (avcodec_receive_frame(f.video, f.frame.get()) >= 0) if (!show()) return false;
    }
    avcodec_send_packet(f.video, nullptr);
    while (avcodec_receive_frame(f.video, f.frame.get()) >= 0) if (!show()) return false;
    if (shown == 0) return false;
    // The last picture has its time as well, and so has the end of the sound.
    f.sound(1e9);
    if (!until(std::clamp(double(m_seconds), end, end + 1), f)) return false;
    m_position = std::max(end, double(m_seconds));
    // Where some of it was missing it wasn't all shown.
    return end > f.length - 0.5;
}

} // namespace kumori
