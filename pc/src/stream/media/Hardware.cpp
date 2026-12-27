#include "stream/media/Hardware.h"

#include <QDir>
#include <QLoggingCategory>
#include <QThread>

#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#ifdef Q_OS_LINUX
#include <fcntl.h>
#include <ffnvcodec/dynlink_loader.h>
#include <unistd.h>
#include <va/va.h>
#include <va/va_drm.h>
#endif

#ifdef Q_OS_WIN
#include <initguid.h>

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#endif

Q_LOGGING_CATEGORY(hardwareLog, "kumori.hardware")

namespace kumori {

using namespace Qt::StringLiterals;

QString codecName(Codec c) { return c == Codec::H264 ? u"H264"_s : c == Codec::Hevc ? u"HEVC"_s : u"AV1"_s; }

QString decodeName(Decode d)
{
    switch (d) {
    case Decode::Vaapi: return u"VA-API"_s;
    case Decode::Cuda: return u"NVDEC"_s;
    case Decode::V4l2: return u"V4L2"_s;
    case Decode::D3d11: return u"D3D11"_s;
    case Decode::Software: return u"Software"_s;
    }
    return {};
}

namespace hardware {

namespace {

struct Findings {
    std::mutex lock;
    std::condition_variable changed;
    bool described = false, looked = false, looking = false;
    Graphics graphics;
    std::map<Codec, std::vector<Way>> ways;
#ifdef Q_OS_WIN
    Microsoft::WRL::ComPtr<ID3D11Device> device;
#endif
};
Findings& found()
{
    static Findings f;
    return f;
}

#ifdef Q_OS_LINUX

void lookAtVaapi(const QString& node, std::map<Codec, std::vector<Way>>& out)
{
    const int fd = ::open(node.toUtf8().constData(), O_RDWR | O_CLOEXEC);
    if (fd < 0) return;
    VADisplay display = vaGetDisplayDRM(fd);
    int major = 0, minor = 0;
    vaSetErrorCallback(display, [](void*, const char*) {}, nullptr);
    vaSetInfoCallback(display, [](void*, const char*) {}, nullptr);
    if (display && vaInitialize(display, &major, &minor) == VA_STATUS_SUCCESS) {
        const auto check = [&](Codec codec, std::initializer_list<VAProfile> profiles) {
            for (const VAProfile p : profiles) {
                std::vector<VAEntrypoint> entries(std::max(1, vaMaxNumEntrypoints(display)));
                int count = 0;
                if (vaQueryConfigEntrypoints(display, p, entries.data(), &count) != VA_STATUS_SUCCESS) continue;
                if (std::find(entries.begin(), entries.begin() + count, VAEntrypointVLD) == entries.begin() + count) continue;
                VAConfigID config = 0;
                VAConfigAttrib format{VAConfigAttribRTFormat, VA_RT_FORMAT_YUV420};
                if (vaCreateConfig(display, p, VAEntrypointVLD, &format, 1, &config) != VA_STATUS_SUCCESS) continue;
                QSize largest;
                unsigned n = 0;
                if (vaQuerySurfaceAttributes(display, config, nullptr, &n) == VA_STATUS_SUCCESS && n) {
                    std::vector<VASurfaceAttrib> attributes(n);
                    if (vaQuerySurfaceAttributes(display, config, attributes.data(), &n) == VA_STATUS_SUCCESS) {
                        for (unsigned i = 0; i < n; ++i) {
                            if (attributes[i].type == VASurfaceAttribMaxWidth) largest.setWidth(attributes[i].value.value.i);
                            if (attributes[i].type == VASurfaceAttribMaxHeight) largest.setHeight(attributes[i].value.value.i);
                        }
                    }
                }
                vaDestroyConfig(display, config);
                out[codec].push_back({Decode::Vaapi, node, largest});
                return;
            }
        };
        check(Codec::H264, {VAProfileH264High, VAProfileH264Main, VAProfileH264ConstrainedBaseline});
        check(Codec::Hevc, {VAProfileHEVCMain});
        check(Codec::Av1, {VAProfileAV1Profile0});
        if (const auto hevc = out.find(Codec::Hevc); hevc != out.end() && hevc->second.back().device == node) {
            VAConfigID config = 0;
            VAConfigAttrib format{VAConfigAttribRTFormat, VA_RT_FORMAT_YUV420_10};
            if (vaCreateConfig(display, VAProfileHEVCMain10, VAEntrypointVLD, &format, 1, &config) == VA_STATUS_SUCCESS) {
                hevc->second.back().deep = true;
                vaDestroyConfig(display, config);
            }
        }
        qCInfo(hardwareLog) << "VA-API" << node << vaQueryVendorString(display) << "h264" << out.contains(Codec::H264) << "hevc" << out.contains(Codec::Hevc) << "av1" << out.contains(Codec::Av1);
        vaTerminate(display);
    }
    ::close(fd);
}

void lookAtCuda(std::map<Codec, std::vector<Way>>& out)
{
    CudaFunctions* cuda = nullptr;
    CuvidFunctions* cuvid = nullptr;
    if (cuda_load_functions(&cuda, nullptr) == 0 && cuvid_load_functions(&cuvid, nullptr) == 0 && cuda->cuInit(0) == CUDA_SUCCESS) {
        CUdevice device = 0;
        CUcontext context = nullptr;
        if (cuda->cuDeviceGet(&device, 0) == CUDA_SUCCESS && cuda->cuCtxCreate(&context, 0, device) == CUDA_SUCCESS) {
            const auto check = [&](Codec codec, cudaVideoCodec id) {
                CUVIDDECODECAPS caps{};
                caps.eCodecType = id;
                caps.eChromaFormat = cudaVideoChromaFormat_420;
                if (cuvid->cuvidGetDecoderCaps && cuvid->cuvidGetDecoderCaps(&caps) == CUDA_SUCCESS && caps.bIsSupported)
                    out[codec].push_back({Decode::Cuda, {}, QSize(int(caps.nMaxWidth), int(caps.nMaxHeight))});
                else return;
                caps = {};
                caps.eCodecType = id;
                caps.eChromaFormat = cudaVideoChromaFormat_420;
                caps.nBitDepthMinus8 = 2;
                out[codec].back().deep = cuvid->cuvidGetDecoderCaps(&caps) == CUDA_SUCCESS && caps.bIsSupported;
            };
            check(Codec::H264, cudaVideoCodec_H264);
            check(Codec::Hevc, cudaVideoCodec_HEVC);
            check(Codec::Av1, cudaVideoCodec_AV1);
            cuda->cuCtxDestroy(context);
            qCInfo(hardwareLog) << "NVDEC h264" << out.contains(Codec::H264) << "hevc" << out.contains(Codec::Hevc) << "av1" << out.contains(Codec::Av1);
        }
    }
    cuvid_free_functions(&cuvid);
    cuda_free_functions(&cuda);
}

std::map<Codec, std::vector<Way>> lookAround(const Graphics& g)
{
    std::map<Codec, std::vector<Way>> first, others;
    // The card that draws the window comes first: its decoder can hand over pictures without
    // copying them. A second card is still better than none.
    if (g.nvidia) lookAtCuda(first);
    else if (!g.renderNode.isEmpty()) lookAtVaapi(g.renderNode, first);
    const auto nodes = QDir(u"/dev/dri"_s).entryList({u"renderD*"_s}, QDir::System, QDir::Name);
    for (const auto& n : nodes) {
        const QString path = u"/dev/dri/"_s + n;
        if (path != g.renderNode || g.nvidia) lookAtVaapi(path, others);
    }
    if (!g.nvidia) lookAtCuda(others);
    std::map<Codec, std::vector<Way>> out;
    const bool v4l2 = !QDir(u"/dev"_s).entryList({u"video1?"_s}, QDir::System).isEmpty();
    for (const Codec c : AllCodecs) {
        out[c] = first[c];
        out[c].insert(out[c].end(), others[c].begin(), others[c].end());
        if (out[c].empty() && v4l2) out[c].push_back({Decode::V4l2, {}, {}});
    }
    return out;
}

#elif defined(Q_OS_WIN)

using Microsoft::WRL::ComPtr;

// D3D11_DECODER_PROFILE_AV1_VLD_PROFILE0, which is newer than some copies of the headers.
constexpr GUID Av1Main{0xb8be4ccb, 0xcf53, 0x46ba, {0x8d, 0x59, 0xd6, 0xb8, 0xa6, 0xda, 0x5d, 0x2a}};

// Intel's graphics before the sixth generation decode HEVC partly with shaders: it works, but not
// at the speed of a stream. They are the ones that stop short of this feature level.
bool decodesWithShaders(ID3D11Device* device)
{
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    DXGI_ADAPTER_DESC about{};
    if (FAILED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) || FAILED(dxgi->GetAdapter(&adapter)) || FAILED(adapter->GetDesc(&about))) return false;
    if (about.VendorId != 0x8086) return false;
    static constexpr D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_12_0, D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0};
    D3D_FEATURE_LEVEL has = D3D_FEATURE_LEVEL_12_0;
    ComPtr<ID3D11Device> trial;
    D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, levels, UINT(std::size(levels)), D3D11_SDK_VERSION, &trial, &has, nullptr);
    return has < D3D_FEATURE_LEVEL_12_0;
}

std::map<Codec, std::vector<Way>> lookAround(const Graphics&)
{
    std::map<Codec, std::vector<Way>> out;
    ComPtr<ID3D11Device> device;
    device.Attach(hardware::device());
    // Only where there is no window, as in the tests.
    if (!device) D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, nullptr);
    ComPtr<ID3D11VideoDevice> video;
    if (!device || FAILED(device.As(&video))) return out;
    std::vector<GUID> offered(video->GetVideoDecoderProfileCount());
    for (UINT i = 0; i < offered.size(); ++i) video->GetVideoDecoderProfile(i, &offered[i]);
    const auto check = [&](Codec codec, std::initializer_list<GUID> profiles, bool slow) {
        for (const GUID& profile : profiles) {
            BOOL takes = FALSE;
            if (std::ranges::find(offered, profile) == offered.end()) continue;
            if (FAILED(video->CheckVideoDecoderFormat(&profile, DXGI_FORMAT_NV12, &takes)) || !takes) continue;
            // There is no question for the largest size, only for one size at a time.
            for (const QSize size : {QSize(8192, 4320), QSize(5120, 2880), QSize(4096, 2304), QSize(3840, 2160), QSize(2560, 1600), QSize(1920, 1088)}) {
                const D3D11_VIDEO_DECODER_DESC wanted{profile, UINT(size.width()), UINT(size.height()), DXGI_FORMAT_NV12};
                UINT ways = 0;
                if (FAILED(video->GetVideoDecoderConfigCount(&wanted, &ways)) || !ways) continue;
                out[codec].push_back({Decode::D3d11, {}, size, slow});
                return;
            }
        }
    };
    check(Codec::H264, {D3D11_DECODER_PROFILE_H264_VLD_NOFGT}, false);
    check(Codec::Hevc, {D3D11_DECODER_PROFILE_HEVC_VLD_MAIN}, decodesWithShaders(device.Get()));
    check(Codec::Av1, {Av1Main}, false);
    for (const auto& [codec, ways] : out) qCInfo(hardwareLog).noquote() << "D3D11" << codecName(codec) << ways.front().largest << (ways.front().slow ? "slow" : "");
    return out;
}

#else

std::map<Codec, std::vector<Way>> lookAround(const Graphics&) { return {}; }

#endif

const Findings& wait()
{
    auto& f = found();
    look();
    std::unique_lock hold(f.lock);
    f.changed.wait(hold, [&] { return f.looked; });
    return f;
}

} // namespace

void describe(const Graphics& g)
{
    auto& f = found();
    std::scoped_lock hold(f.lock);
    if (f.described) return;
    f.graphics = g;
    f.described = true;
    f.changed.notify_all();
    qCInfo(hardwareLog) << "drawing on" << g.renderNode << "nvidia" << g.nvidia << "dmabuf" << g.dmabuf << "modifiers" << g.modifiers;
}

#ifdef Q_OS_WIN
void setDevice(ID3D11Device* device)
{
    auto& f = found();
    std::scoped_lock hold(f.lock);
    f.device = device;
}

ID3D11Device* device()
{
    auto& f = found();
    std::scoped_lock hold(f.lock);
    return Microsoft::WRL::ComPtr<ID3D11Device>(f.device).Detach();
}
#endif

void look()
{
    auto& f = found();
    std::scoped_lock hold(f.lock);
    if (f.looking) return;
    f.looking = true;
    std::thread([&f] {
        Graphics g;
        {
            std::unique_lock hold(f.lock);
            // Without a window there is nothing to wait for.
            f.changed.wait_for(hold, std::chrono::seconds(3), [&] { return f.described; });
            f.described = true;
            g = f.graphics;
        }
        auto ways = lookAround(g);
        std::scoped_lock hold(f.lock);
        f.ways = std::move(ways);
        f.looked = true;
        f.changed.notify_all();
    }).detach();
}

const Graphics& graphics() { return wait().graphics; }

std::vector<Way> ways(Codec c)
{
    const auto& f = wait();
    std::vector<Way> out;
    if (const auto it = f.ways.find(c); it != f.ways.end()) out = it->second;
    out.push_back({Decode::Software, {}, {}});
    return out;
}

bool decodesInHardware(Codec c, QSize size)
{
    for (const auto& w : ways(c)) {
        if (w.decode == Decode::Software || w.slow) continue;
        if (size.isEmpty() || w.largest.isEmpty() || (size.width() <= w.largest.width() && size.height() <= w.largest.height())) return true;
    }
    return false;
}

bool decodesDeep(Codec c, QSize size)
{
    for (const auto& w : ways(c)) if (w.largest.isEmpty() || (size.width() <= w.largest.width() && size.height() <= w.largest.height())) return w.deep;
    return false;
}

std::vector<Codec> preferred(QSize size, int)
{
    // AV1 and HEVC need far fewer bits than H.264 for the same picture, but only where a chip
    // decodes them. Without one H.264 is the lightest on the processor.
    std::vector<Codec> out;
    for (const Codec c : AllCodecs) if (decodesInHardware(c, size)) out.push_back(c);
    for (const Codec c : {Codec::H264, Codec::Hevc, Codec::Av1}) if (std::ranges::find(out, c) == out.end()) out.push_back(c);
    return out;
}

} // namespace hardware
} // namespace kumori
