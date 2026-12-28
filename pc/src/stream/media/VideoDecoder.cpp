#include "stream/media/VideoDecoder.h"

#include "core/Thread.h"

#include <QLoggingCategory>

#include <algorithm>
#include <chrono>
#include <utility>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/hwcontext.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

#ifdef Q_OS_WIN
#include <d3d11.h>
extern "C" {
#include <libavutil/hwcontext_d3d11va.h>
}
#endif

Q_LOGGING_CATEGORY(decodeLog, "kumori.decode")

namespace kumori {

static AVHWDeviceType deviceType(Decode d)
{
    switch (d) {
    case Decode::Vaapi: return AV_HWDEVICE_TYPE_VAAPI;
    case Decode::Cuda: return AV_HWDEVICE_TYPE_CUDA;
    case Decode::D3d11: return AV_HWDEVICE_TYPE_D3D11VA;
    default: return AV_HWDEVICE_TYPE_NONE;
    }
}

static AVPixelFormat surfaceFormat(Decode d)
{
    switch (d) {
    case Decode::Vaapi: return AV_PIX_FMT_VAAPI;
    case Decode::Cuda: return AV_PIX_FMT_CUDA;
    case Decode::D3d11: return AV_PIX_FMT_D3D11;
    case Decode::V4l2: return AV_PIX_FMT_DRM_PRIME;
    default: return AV_PIX_FMT_NONE;
    }
}

// The driver offers what it can fill. Anything but the format asked for would be a silent fall to
// the processor, so that is refused and the next way is tried instead.
static AVPixelFormat pickFormat(AVCodecContext* c, const AVPixelFormat* offered)
{
    const auto wanted = AVPixelFormat(reinterpret_cast<std::intptr_t>(c->opaque));
    for (auto* f = offered; *f != AV_PIX_FMT_NONE; ++f) if (*f == wanted) return *f;
    return AV_PIX_FMT_NONE;
}

// Decodes on the card the window is drawn with, where that is known.
static AVBufferRef* makeDevice(const hardware::Way& way, [[maybe_unused]] bool inPlace)
{
    AVBufferRef* made = nullptr;
#ifdef Q_OS_WIN
    if (ID3D11Device* device = hardware::device()) {
        made = av_hwdevice_ctx_alloc(AV_HWDEVICE_TYPE_D3D11VA);
        auto* d3d = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(made->data)->hwctx);
        d3d->device = device; // released with the context
        // Intel's chips can draw a picture from where it was decoded. The others get a copy on the
        // card, because sampling a decoder's texture is slow or wrong with some of their drivers.
        if (inPlace) d3d->BindFlags |= D3D11_BIND_SHADER_RESOURCE;
        if (av_hwdevice_ctx_init(made) < 0) av_buffer_unref(&made);
        return made;
    }
#endif
    av_hwdevice_ctx_create(&made, deviceType(way.decode), way.device.isEmpty() ? nullptr : way.device.toUtf8().constData(), nullptr, 0);
    return made;
}

VideoDecoder::VideoDecoder(Codec codec, QSize size, std::shared_ptr<PictureFeed> feed)
    : m_codec(codec), m_size(size), m_feed(std::move(feed)), m_packet(av_packet_alloc())
{
    m_refusals = m_feed->refusals();
    m_thread = std::thread([this] { run(); });
}

VideoDecoder::~VideoDecoder()
{
    {
        std::scoped_lock hold(m_lock);
        m_quit = true;
        m_more.notify_all();
    }
    m_thread.join();
    shut();
    av_packet_free(&m_packet);
}

VideoDecoder::Counters VideoDecoder::counters() const
{
    std::scoped_lock hold(m_lock);
    return m_counters;
}

void VideoDecoder::submit(AccessUnit unit)
{
    std::scoped_lock hold(m_lock);
    // A decoder that has fallen this far behind only gets later. Start again at a fresh picture.
    if (m_queue.size() > 24) {
        m_queue.clear();
        m_needKey = true;
    }
    m_queue.push_back(std::move(unit));
    m_more.notify_one();
}

bool VideoDecoder::open()
{
    while (m_way < m_ways.size()) {
        const auto& way = m_ways[m_way];
        const AVCodecID id = m_codec == Codec::H264 ? AV_CODEC_ID_H264 : m_codec == Codec::Hevc ? AV_CODEC_ID_HEVC : AV_CODEC_ID_AV1;
        const AVCodec* codec = nullptr;
        if (way.decode == Decode::V4l2) codec = avcodec_find_decoder_by_name(m_codec == Codec::H264 ? "h264_v4l2m2m" : m_codec == Codec::Hevc ? "hevc_v4l2m2m" : "");
        else if (m_codec == Codec::Av1) codec = avcodec_find_decoder_by_name(way.decode == Decode::Software ? "libdav1d" : "av1");
        if (!codec && way.decode != Decode::V4l2) codec = avcodec_find_decoder(id);
        if (codec && (m_context = avcodec_alloc_context3(codec))) {
            m_context->flags |= AV_CODEC_FLAG_LOW_DELAY;
            m_context->width = m_context->coded_width = m_size.width();
            m_context->height = m_context->coded_height = m_size.height();
            m_context->pkt_timebase = {1, 90000};
            bool ready = true;
            if (way.decode == Decode::Software) {
                // Slices of one picture are shared out. Decoding several pictures side by side
                // would add a picture of delay for each.
                m_context->thread_type = FF_THREAD_SLICE;
                m_context->thread_count = std::clamp(int(std::thread::hardware_concurrency()), 1, 8);
                if (m_codec == Codec::Av1) av_opt_set_int(m_context->priv_data, "max_frame_delay", 1, 0);
            } else {
                m_context->thread_count = 1;
                m_context->extra_hw_frames = 6;
                if (deviceType(way.decode) != AV_HWDEVICE_TYPE_NONE) {
                    m_context->hw_device_ctx = makeDevice(way, inPlace());
                    ready = m_context->hw_device_ctx;
#ifdef Q_OS_WIN
                    if (ready) m_device = static_cast<AVD3D11VADeviceContext*>(reinterpret_cast<AVHWDeviceContext*>(m_context->hw_device_ctx->data)->hwctx)->device;
#endif
                }
                m_context->opaque = reinterpret_cast<void*>(std::intptr_t(surfaceFormat(way.decode)));
                m_context->get_format = pickFormat;
            }
            if (ready && avcodec_open2(m_context, codec, nullptr) == 0) {
                m_copy = false;
                qCInfo(decodeLog).noquote() << codecName(m_codec) << "with" << decodeName(way.decode);
                std::scoped_lock hold(m_lock);
                m_counters.way = decodeName(way.decode);
                return true;
            }
            avcodec_free_context(&m_context);
        }
        ++m_way;
    }
    return false;
}

void VideoDecoder::shut()
{
    avcodec_free_context(&m_context);
    m_waiting.clear();
    m_device = nullptr;
}

// A driver that was updated or had to restart takes its device with it, and the window gets a new
// one. The decoder follows it there.
VideoDecoder::Device VideoDecoder::deviceState() const
{
#ifdef Q_OS_WIN
    if (ID3D11Device* now = hardware::device()) {
        const bool lost = now->GetDeviceRemovedReason() != S_OK;
        now->Release();
        if (lost) return Device::Gone;
        if (m_device && now != m_device) return Device::Changed;
    }
#endif
    return Device::Fine;
}

// Whether the window draws straight from what a Direct3D decoder filled.
bool VideoDecoder::inPlace() const
{
    return m_ways[m_way].decode == Decode::D3d11 && !m_apart && hardware::graphics().dmabuf;
}

void VideoDecoder::nextWay()
{
    const bool apart = inPlace();
    qCInfo(decodeLog).noquote() << "leaving" << decodeName(m_ways[m_way].decode) << (apart ? "in place" : "");
    shut();
    // The same chip with a copy on the card is still far better than what comes after it.
    if (apart) m_apart = true;
    // Software is the last resort, so it is opened again rather than given up.
    else if (m_way + 1 < m_ways.size()) ++m_way;
    m_errors = m_silent = 0;
    std::scoped_lock hold(m_lock);
    m_needKey = true;
}

bool VideoDecoder::deliver(FramePtr frame, std::chrono::steady_clock::time_point came)
{
    if (m_feed->refusals() != m_refusals) {
        m_refusals = m_feed->refusals();
        // The window could not draw the picture where it lies. Read it back from now on; if even
        // that is refused, this way is of no use.
        if (m_copy || inPlace()) {
            m_unwanted = true;
            return false;
        }
        m_copy = true;
        qCInfo(decodeLog) << "copying pictures";
    }
    const auto format = AVPixelFormat(frame->format);
    if (format == AV_PIX_FMT_VAAPI && !m_copy) {
        FramePtr shared(av_frame_alloc());
        shared->format = AV_PIX_FMT_DRM_PRIME;
        // This waits for the decoder to finish the picture, here and not while drawing.
        if (hardware::graphics().dmabuf && av_hwframe_map(shared.get(), frame.get(), AV_HWFRAME_MAP_READ | AV_HWFRAME_MAP_DIRECT) == 0) {
            av_frame_copy_props(shared.get(), frame.get());
            m_feed->offer(std::move(shared), came);
            return true;
        }
        m_copy = true;
    }
    if (format == AV_PIX_FMT_CUDA && !hardware::graphics().nvidia) m_copy = true;
    if (m_copy && frame->hw_frames_ctx) {
        FramePtr copy(av_frame_alloc());
        if (av_hwframe_transfer_data(copy.get(), frame.get(), 0) < 0) return false;
        av_frame_copy_props(copy.get(), frame.get());
        frame = std::move(copy);
    }
    m_feed->offer(std::move(frame), came);
    return true;
}

bool VideoDecoder::decode(const AccessUnit& unit)
{
    const auto started = std::chrono::steady_clock::now();
    av_packet_unref(m_packet);
    if (av_new_packet(m_packet, int(unit.data.size())) < 0) return false;
    std::memcpy(m_packet->data, unit.data.data(), unit.data.size());
    if (unit.key) m_packet->flags |= AV_PKT_FLAG_KEY;
    // FFmpeg can give back an earlier picture. Its timestamp travels with it, even then.
    if (unit.came != std::chrono::steady_clock::time_point{}) {
        m_packet->pts = unit.frame;
        m_waiting.push_back({unit.frame, std::uint32_t(unit.data.size()), unit.came, started});
        if (m_waiting.size() > 64) m_waiting.pop_front(); // some pictures never come out
    }
    int sent = avcodec_send_packet(m_context, m_packet);
    if (sent < 0 && sent != AVERROR(EAGAIN)) return false;
    bool any = false;
    while (true) {
        FramePtr frame(av_frame_alloc());
        const int got = avcodec_receive_frame(m_context, frame.get());
        if (got == AVERROR(EAGAIN) && sent == AVERROR(EAGAIN)) {
            sent = avcodec_send_packet(m_context, m_packet);
            if (sent < 0) return false;
            continue;
        }
        if (got == AVERROR(EAGAIN) || got == AVERROR_EOF) break;
        if (got < 0) return false;
        const QSize size(frame->width, frame->height);
        if (const auto look = std::tuple(int(frame->color_range), int(frame->colorspace), int(frame->color_primaries), int(frame->color_trc), int(frame->chroma_location)); std::exchange(m_look, look) != look) {
            const auto kind = frame->hw_frames_ctx ? reinterpret_cast<AVHWFramesContext*>(frame->hw_frames_ctx->data)->sw_format : AVPixelFormat(frame->format);
            const auto* about = av_pix_fmt_desc_get(kind);
            {
                std::scoped_lock hold(m_lock);
                m_counters.bits = about ? about->comp[0].depth : 0;
                m_counters.hdr = frame->color_trc == AVCOL_TRC_SMPTE2084 || (frame->color_trc == AVCOL_TRC_UNSPECIFIED && frame->color_primaries == AVCOL_PRI_BT2020);
            }
            qCInfo(decodeLog) << "pictures of" << size << av_get_pix_fmt_name(kind) << "with range" << frame->color_range << "colours" << frame->colorspace << "of" << frame->color_primaries << "light" << frame->color_trc << "chroma at" << frame->chroma_location;
        }
        Stamp stamp;
        if (const auto it = std::ranges::find(m_waiting, frame->pts, &Stamp::frame); it != m_waiting.end()) {
            stamp = *it;
            m_waiting.erase(it);
        }
        if (!deliver(std::move(frame), stamp.came)) return false;
        any = true;
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
        {
            std::scoped_lock hold(m_lock);
            ++m_counters.decoded;
            m_counters.milliseconds = m_counters.milliseconds < 0 ? ms : m_counters.milliseconds * 0.9 + ms * 0.1;
            m_counters.size = size;
        }
        if (onDecoded) onDecoded(stamp);
    }
    // Some streams and drivers hold a picture or two back, which is no fault. One that takes a whole
    // run of them and shows nothing is.
    m_silent = any ? 0 : m_silent + 1;
    return m_silent < 12;
}

void VideoDecoder::run()
{
    nameStreamThread("kumori-decode");
    av_log_set_level(AV_LOG_ERROR);
    m_ways = hardware::ways(m_codec);
    // Leave out what is too small for this stream.
    std::erase_if(m_ways, [this](const hardware::Way& w) { return !w.largest.isEmpty() && (w.largest.width() < m_size.width() || w.largest.height() < m_size.height()); });
    while (true) {
        AccessUnit unit;
        bool ask = false;
        {
            std::unique_lock hold(m_lock);
            m_more.wait(hold, [this] { return m_quit || !m_queue.empty(); });
            if (m_quit) return;
            unit = std::move(m_queue.front());
            m_queue.pop_front();
            if (m_needKey && !unit.key) ask = true;
            else m_needKey = false;
        }
        if (ask) {
            if (onKeyframeNeeded) onKeyframeNeeded();
            continue;
        }
        if (const auto device = deviceState(); device != Device::Fine && m_ways[std::min(m_way, m_ways.size() - 1)].decode != Decode::Software) {
            shut();
            // Until the window has its new one there is nothing to decode on.
            if (device == Device::Gone || !unit.key) {
                {
                    std::scoped_lock hold(m_lock);
                    m_needKey = true;
                }
                if (onKeyframeNeeded) onKeyframeNeeded();
                continue;
            }
        }
        if (!m_context && !open()) continue;
        if (decode(unit)) {
            m_errors = 0;
            continue;
        }
        const bool mute = std::exchange(m_silent, 0) >= 12;
        {
            std::scoped_lock hold(m_lock);
            ++m_counters.failed;
            m_needKey = true;
        }
        // One broken picture is the network's doing. A fresh one that will not decode is this way
        // of decoding.
        if ((unit.key && ++m_errors >= 2) || std::exchange(m_unwanted, false) || mute) nextWay();
        else if (m_context) {
            avcodec_flush_buffers(m_context);
            m_waiting.clear();
        }
        if (onKeyframeNeeded) onKeyframeNeeded();
    }
}

} // namespace kumori
