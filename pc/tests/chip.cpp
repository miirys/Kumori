// What Kumori does on a computer whose video chip can less than the one it is run on, or gives up:
//
//   chip all|sixth|fifth|none|small|unshared|fails clip.h264 clip.h265
//
// It stands between the app and VA-API and takes things away. The clips are made like the
// ones for `rig`, in eight bits.

#include "pretend.h"
#include "stream/media/Hardware.h"
#include "stream/media/VideoDecoder.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QThread>

#include <atomic>
#include <cstdio>
#include <string_view>

#include <dlfcn.h>
#include <va/va.h>
#include <va/va_drmcommon.h>

static std::string_view chip;
static std::atomic<int> pictures = 0;

template<typename F> static F real(const char* name) { return reinterpret_cast<F>(dlsym(RTLD_NEXT, name)); }

extern "C" {

VAStatus vaInitialize(VADisplay d, int* major, int* minor)
{
    static const auto next = real<decltype(&vaInitialize)>("vaInitialize");
    return chip == "none" ? VA_STATUS_ERROR_UNKNOWN : next(d, major, minor);
}

VAStatus vaCreateConfig(VADisplay d, VAProfile profile, VAEntrypoint entry, VAConfigAttrib* list, int count, VAConfigID* id)
{
    static const auto next = real<decltype(&vaCreateConfig)>("vaCreateConfig");
    const bool hevc = profile == VAProfileHEVCMain || profile == VAProfileHEVCMain10;
    if (chip != "all" && profile == VAProfileAV1Profile0) return VA_STATUS_ERROR_UNSUPPORTED_PROFILE; // no clip of it
    if (chip == "sixth" && profile == VAProfileHEVCMain10) return VA_STATUS_ERROR_UNSUPPORTED_PROFILE;
    if (chip == "fifth" && hevc) return VA_STATUS_ERROR_UNSUPPORTED_PROFILE;
    return next(d, profile, entry, list, count, id);
}

VAStatus vaQuerySurfaceAttributes(VADisplay d, VAConfigID config, VASurfaceAttrib* list, unsigned* count)
{
    static const auto next = real<decltype(&vaQuerySurfaceAttributes)>("vaQuerySurfaceAttributes");
    const auto status = next(d, config, list, count);
    if (chip == "small" && list) for (unsigned i = 0; i < *count; ++i) if (list[i].type == VASurfaceAttribMaxWidth) list[i].value.value.i = 1920;
    return status;
}

VAStatus vaEndPicture(VADisplay d, VAContextID context)
{
    static const auto next = real<decltype(&vaEndPicture)>("vaEndPicture");
    const auto status = next(d, context);
    return chip == "fails" && ++pictures > 40 ? VA_STATUS_ERROR_DECODING_ERROR : status;
}

VAStatus vaExportSurfaceHandle(VADisplay d, VASurfaceID surface, uint32_t type, uint32_t flags, void* to)
{
    static const auto next = real<decltype(&vaExportSurfaceHandle)>("vaExportSurfaceHandle");
    return chip == "unshared" ? VA_STATUS_ERROR_UNIMPLEMENTED : next(d, surface, type, flags, to);
}

} // extern "C"

int main(int argc, char** argv)
{
    using namespace kumori;
    QCoreApplication app(argc, argv);
    if (argc < 4) return 2;
    chip = argv[1];
    hardware::describe({.name = QStringLiteral("test"), .renderNode = QStringLiteral("/dev/dri/renderD128"), .dmabuf = true, .modifiers = true});
    const QSize size(2560, 1440);
    const Codec codec = hardware::preferred(size, 60).front();
    std::printf("%s: asks for %s, ten bits %s", argv[1], qPrintable(codecName(codec)), hardware::decodesDeep(Codec::Hevc, size) ? "yes" : "no");
    if (codec == Codec::Av1) {
        std::puts("");
        return 0;
    }
    QFile f(QString::fromLocal8Bit(argv[codec == Codec::H264 ? 2 : 3]));
    if (!f.open(QIODevice::ReadOnly)) return 2;
    const auto coded = picturesOf(f.readAll());
    const auto feed = std::make_shared<PictureFeed>();
    std::atomic<bool> fresh = false;
    std::atomic<int> asked = 0, out = 0;
    VideoDecoder decoder(codec, size, feed);
    decoder.onKeyframeNeeded = [&] { fresh = true; ++asked; };
    decoder.onDecoded = [&](const auto&) { ++out; };
    qint64 longest = 0;
    QElapsedTimer since;
    since.start();
    const QString first = decodeName(hardware::ways(codec).front().decode);
    for (std::size_t i = 0, n = 0; n < 150; ++i, ++n) {
        if (i == coded.size() || fresh.exchange(false)) i = 0; // the clip begins with a whole picture
        const int before = out;
        decoder.submit({Bytes(coded[i].begin(), coded[i].end()), i == 0});
        for (int ms = 0; ms < 16; ++ms) {
            QThread::msleep(1);
            if (out != before) {
                longest = std::max(longest, since.restart());
                break;
            }
        }
        bool more = false;
        feed->take(more);
    }
    const auto c = decoder.counters();
    std::printf(" | %s then %s, %lld of 150 pictures, %d fresh ones asked for, longest wait %lld ms, %.1f ms each\n", qPrintable(first), qPrintable(c.way), c.decoded, int(asked), longest, c.milliseconds);
    return c.decoded > 100 ? 0 : 1;
}
