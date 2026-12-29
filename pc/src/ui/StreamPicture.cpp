#include "ui/StreamPicture.h"

#include "app/Player.h"
#include "core/Thread.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"
#include "ui/HdrWindow.h"
#include "ui/SmallPictures.h"

#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMatrix4x4>
#ifndef Q_OS_WIN
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#endif
#include <QQuickWindow>
#include <QRunnable>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QSGRendererInterface>
#include <QSGTexture>
#include <QThread>

#include <atomic>
#include <cmath>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
#include <libavutil/pixdesc.h>
}

#ifdef Q_OS_LINUX
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <ffnvcodec/dynlink_loader.h>
#include <libdrm/drm_fourcc.h>
extern "C" {
#include <libavutil/hwcontext_cuda.h>
#include <libavutil/hwcontext_drm.h>
}
#ifndef EGL_DRM_RENDER_NODE_FILE_EXT
#define EGL_DRM_RENDER_NODE_FILE_EXT 0x3377
#endif
#endif
#ifdef Q_OS_WIN
#include "ui/D3d11Planes.h"

#include <d3d11_4.h>
#include <dxgi1_2.h>
#include <wrl/client.h>
#endif

Q_LOGGING_CATEGORY(pictureLog, "kumori.picture")

namespace kumori {

using namespace Qt::StringLiterals;

// What the item, its node and the decoder's wake-up share. They live on three threads.
struct PictureLine {
    std::atomic<bool> asked{false};               // a drawing is on its way
    std::atomic<QQuickWindow*> window{nullptr};   // set where drawing has a thread of its own
    std::atomic<int> generation{-1};              // the stream the node shows, or -1 without a node
    std::atomic<int> width{0}, height{0};
};

namespace {

// Draws the window again from its render thread, without the interface taking part.
class DrawJob final : public QRunnable {
public:
    DrawJob(QQuickWindow* window, std::shared_ptr<PictureLine> line) : m_window(window), m_line(std::move(line)) {}
    ~DrawJob() override
    {
        if (!m_ran) m_line->asked = false; // the window is not on screen, so the next picture asks again
    }
    void run() override
    {
        m_ran = true;
        m_window->update();
    }

private:
    QQuickWindow* m_window;
    std::shared_ptr<PictureLine> m_line;
    bool m_ran = false;
};

// ---- What the filters come to ----

// The numbers of picture-filters.glsl. As they stand here they change nothing.
struct Treatment {
    QVector4D level{1, 0, 1, 0}; // the picture's, not the filters'
    QVector4D edges, wide;
    QVector4D tilt{0, 0.5f, 0.2f, 4};
    QVector4D tone{1, 0, 0, 0};
    QVector4D colour{1, 0, 0, 0};
    QVector4D mixR{1, 0, 0, 0}, mixG{0, 1, 0, 0}, mixB{0, 0, 1, 0};
    QVector4D shade, shape;
    int copies = 0; // of SmallPictures
    bool any = false;
};
constexpr std::size_t TreatmentBytes = 11 * sizeof(QVector4D);
static_assert(offsetof(Treatment, copies) == TreatmentBytes);

using Mix = QMatrix3x3;

Mix mix(std::initializer_list<float> rows) { return Mix(rows.begin()); }

// `much` of one mix and the rest of the colours as they are.
Mix partly(const Mix& m, double much)
{
    Mix out;
    for (int i = 0; i < 3; ++i) for (int j = 0; j < 3; ++j) out(i, j) = float((i == j ? 1 - much : 0) + much * m(i, j));
    return out;
}

// The order is the same whatever order they were added in: what is found in the picture first, then
// light, then colour, then what lies on top of it.
Treatment treatment(const std::vector<Filters::Filter>& filters)
{
    Treatment t;
    const auto of = [&](const char* id, const char* slider) {
        for (const auto& f : filters) if (f.id == QLatin1String(id)) return f.values.value(QLatin1String(slider)).toDouble() / 100;
        return 0.0;
    };
    const Mix grey = mix({0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f, 0.2126f, 0.7152f, 0.0722f});

    const double fine = 1 - (1 - of("sharpen", "amount")) * (1 - 0.7 * of("details", "sharpen"));
    t.edges = QVector4D(float(fine), float(1 / (0.016 + 0.11 * of("sharpen", "grain"))), float(of("sharpenPlus", "amount")), float(of("sharpenPlus", "texture")));
    const double clarity = of("details", "clarity"), toning = of("details", "toning"), bloom = of("details", "bloom");
    t.wide = QVector4D(float(clarity * (clarity > 0 ? 1.3 : 0.75)), float(toning), float(bloom * 0.9), 0);
    const double area = 0.02 + 0.45 * of("tilt", "area");
    t.tilt = QVector4D(float(of("tilt", "blur")), float(0.5 - 0.4 * of("tilt", "place")), float(area), 1 / 0.22f);

    const double exposure = of("brightness", "exposure"), contrast = of("brightness", "contrast"), highlights = of("brightness", "highlights"), shadows = of("brightness", "shadows"), gamma = of("brightness", "gamma");
    t.tone = QVector4D(float(std::exp2(exposure * 2 / 2.2)), float(contrast * 1.6), float(highlights * (highlights > 0 ? 0.9 : 1.3)), float(shadows * (shadows > 0 ? 1.8 : 0.9)));
    t.colour = QVector4D(float(std::exp2(-0.8 * gamma)), float(of("color", "vibrance")), 0, exposure || contrast || highlights || shadows || gamma || t.wide.x() || t.wide.y() || t.wide.z()); // light that was added is brought back under white there too

    Mix all;
    if (const double heat = of("color", "temperature"); heat != 0) all = partly(heat > 0 ? mix({1, 0, 0, 0, 0.84f, 0, 0, 0, 0.52f}) : mix({0.62f, 0, 0, 0, 0.86f, 0, 0, 0, 1}), std::abs(heat)) * all;
    if (const double tint = of("color", "tintAmount"); tint > 0) {
        const auto part = [turn = of("color", "tint") * 100 / 60](double at) { return float(1 - 0.75 * (1 - std::clamp(std::abs(std::fmod(turn + at, 6) - 3) - 1, 0.0, 1.0))); };
        const Mix over = mix({part(0), 0, 0, 0, part(4), 0, 0, 0, part(2)});
        all = partly(over * partly(grey, 0.5), tint) * all;
    }
    if (const double mono = of("mono", "amount"); mono > 0) all = partly(grey, mono) * all;
    if (const double sepia = of("film", "sepia"); sepia > 0) all = partly(mix({1, 0, 0, 0, 0.78f, 0, 0, 0, 0.5f}) * grey, sepia) * all;
    if (const double night = of("night", "amount"); night > 0) all = partly(mix({1, 0, 0, 0, 0.55f, 0, 0, 0, 0.18f}), night) * all;
    // What an eye of each kind sees (Machado, Oliveira and Fernandes, 2009) is taken from the
    // colours, and what it misses is moved to where it can be seen. Greys stay as they are.
    const auto help = [&](const char* kind, const Mix& sees, const Mix& moved) {
        const double much = of("colorblind", kind);
        if (much > 0) all = partly(Mix() + moved * (Mix() + sees * -1.f), much) * all;
    };
    const Mix toOthers = mix({0, 0, 0, 0.7f, 1, 0, 0.7f, 0, 1});
    help("protan", mix({0.152286f, 1.052583f, -0.204868f, 0.114503f, 0.786281f, 0.099216f, -0.003882f, -0.048116f, 1.051998f}), toOthers);
    help("deutan", mix({0.367322f, 0.860646f, -0.227968f, 0.280085f, 0.672501f, 0.047413f, -0.011820f, 0.042940f, 0.968881f}), toOthers);
    help("tritan", mix({1.255528f, -0.076749f, -0.178779f, -0.078411f, 0.930809f, 0.147602f, 0.004733f, 0.691367f, 0.303900f}), mix({1, 0, 0.7f, 0, 1, 0.7f, 0, 0, 0}));
    if (!all.isIdentity()) {
        t.colour.setZ(1);
        t.mixR = QVector4D(all(0, 0), all(0, 1), all(0, 2), 0);
        t.mixG = QVector4D(all(1, 0), all(1, 1), all(1, 2), 0);
        t.mixB = QVector4D(all(2, 0), all(2, 1), all(2, 2), 0);
    }
    t.shade = QVector4D(float(of("vignette", "amount") * 0.95), float(0.75 * (1 - of("vignette", "size"))), float(of("film", "grain") * 0.35), float(of("letterbox", "size") * 0.25));

    t.copies = (t.wide.x() || t.wide.y() ? SmallPictures::Soft : 0) | (t.wide.z() ? SmallPictures::Glow : 0) | (t.tilt.x() ? SmallPictures::Blur : 0);
    t.any = t.edges.x() || t.edges.z() || t.edges.w() || t.copies || t.colour.w() || t.colour.y() || t.colour.z() || t.shade.x() || t.shade.z() || t.shade.w();
    return t;
}

// ---- The material: three planes and the numbers that turn them into colour ----

struct Look {
    std::array<QSGTexture*, 3> planes{};
    QMatrix4x4 toRgb;
    QVector2D chromaShift;
    bool planar = false;
    QVector4D detail, finish; // see the shader
    bool hdr = false, through = false; // HDR10, and the window takes it as it is
    bool deep = false; // ten bits
    QVector4D within{1, 1, 0, 0}; // the part of the textures the picture fills, and the size of one dot
    Treatment treatment;
    std::array<QSGTexture*, 4> small{};
};

#ifdef Q_OS_WIN
constexpr std::size_t PlainBytes = 208;
#else
constexpr std::size_t PlainBytes = 192;
#endif

// Everything in picture.glsl after the matrix. The opacity is left to whoever draws.
void put(char* data, const Look& look, float opacity, bool filtered, bool among = false)
{
    std::memcpy(data + 64, look.toRgb.constData(), 64);
    const float rest[4] = {look.chromaShift.x(), look.chromaShift.y(), opacity, look.planar ? 1.f : 0.f};
    std::memcpy(data + 128, rest, sizeof(rest));
#ifdef Q_OS_WIN
    std::memcpy(data + 144, &look.within, sizeof(look.within));
#endif
    std::memcpy(data + PlainBytes - 48, &look.detail, sizeof(look.detail));
    std::memcpy(data + PlainBytes - 32, &look.finish, sizeof(look.finish));
    const float brought[4] = {among ? 1.f : 0.f, 0, 0, 0};
    std::memcpy(data + PlainBytes - 16, brought, sizeof(brought));
    if (filtered) std::memcpy(data + PlainBytes, &look.treatment, TreatmentBytes);
}

class PictureShader final : public QSGMaterialShader {
public:
    explicit PictureShader(bool filtered) : m_filtered(filtered)
    {
        const QString name = filtered ? u":/shaders/picture-filters"_s : u":/shaders/picture"_s;
        setShaderFileName(VertexStage, u":/shaders/picture.vert.qsb"_s);
#ifdef Q_OS_WIN
        // Direct3D decoders keep their pictures in one texture of many layers.
        setShaderFileName(FragmentStage, name + u"-layer.frag.qsb"_s);
#else
        setShaderFileName(FragmentStage, name + u".frag.qsb"_s);
#endif
    }
    bool updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*) override;
    void updateSampledImage(RenderState& state, int binding, QSGTexture** texture, QSGMaterial* material, QSGMaterial*) override;

private:
    bool m_filtered;
};

// One with filters and one without, which draws the picture as it is and knows nothing of them.
class PictureMaterial final : public QSGMaterial {
public:
    PictureMaterial(Look* look, bool filtered) : look(look), filtered(filtered) { setFlag(NoBatching); }
    QSGMaterialType* type() const override
    {
        static QSGMaterialType plain, treated;
        return filtered ? &treated : &plain;
    }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override { return new PictureShader(filtered); }
    int compare(const QSGMaterial* other) const override { return this < other ? -1 : this > other ? 1 : 0; }
    Look* const look;
    const bool filtered;
};

bool PictureShader::updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*)
{
    char* data = state.uniformData()->data();
    if (state.isMatrixDirty()) std::memcpy(data, state.combinedMatrix().constData(), 64);
    // Copies are drawn by renderers of their own, and OpenGL has those upside down.
    const Look& look = *static_cast<PictureMaterial*>(material)->look;
    const bool copy = state.projectionMatrix()(1, 1) > 0;
    put(data, look, state.opacity(), m_filtered, look.hdr && (copy || !look.through));
    return true;
}

void PictureShader::updateSampledImage(RenderState&, int binding, QSGTexture** texture, QSGMaterial* material, QSGMaterial*)
{
    const auto& look = *static_cast<PictureMaterial*>(material)->look;
    if (binding >= 1 && binding <= 3) *texture = look.planes[std::size_t(binding - 1)];
    else if (binding >= 4 && binding <= 7) *texture = look.small[std::size_t(binding - 4)];
}

// HDR10, by the picture's own word.
bool isHdr(const AVFrame& f) { return f.color_trc == AVCOL_TRC_SMPTE2084 || (f.color_trc == AVCOL_TRC_UNSPECIFIED && f.color_primaries == AVCOL_PRI_BT2020); }

// Colour as the rig says it was made. Streams that do not say are BT.709 in the limited range.
// `scale` makes what the texture gives a part of the largest value. Only ten bits need one.
QMatrix4x4 colours(const AVFrame& f, double scale)
{
    float kr = 0.2126f, kb = 0.0722f;
    if (f.colorspace == AVCOL_SPC_BT470BG || f.colorspace == AVCOL_SPC_SMPTE170M) kr = 0.299f, kb = 0.114f;
    else if (f.colorspace == AVCOL_SPC_BT2020_NCL || f.colorspace == AVCOL_SPC_BT2020_CL || (f.colorspace == AVCOL_SPC_UNSPECIFIED && isHdr(f))) kr = 0.2627f, kb = 0.0593f;
    const float kg = 1 - kr - kb;
    const bool full = f.color_range == AVCOL_RANGE_JPEG;
    const float top = scale == 1 ? 255.f : 1023.f, step = scale == 1 ? 1.f : 4.f;
    const float ys = full ? 1.f : top / (219 * step), cs = full ? 1.f : top / (224 * step), yo = full ? 0.f : 16 * step / top, co = 128 * step / top;
    const float rv = 2 * (1 - kr) * cs, bu = 2 * (1 - kb) * cs;
    const float gu = -2 * (1 - kb) * kb / kg * cs, gv = -2 * (1 - kr) * kr / kg * cs;
    const float s = float(scale);
    return QMatrix4x4(ys * s, 0, rv * s, -ys * yo - rv * co,
                      ys * s, gu * s, gv * s, -ys * yo - (gu + gv) * co,
                      ys * s, bu * s, 0, -ys * yo - bu * co,
                      0, 0, 0, 1);
}

// Brightness alone, from what the textures give to 0..1 and back.
QVector4D levelOf(const QMatrix4x4& toRgb, bool full) { return {toRgb(0, 0), full ? 0.f : -16.f / 219, 1 / toRgb(0, 0), 0}; }

// Colour samples sit on the left edge of their four pixels, half way down, unless the stream says
// otherwise. The rigs' AV1 has them on the first pixel of the four.
QVector2D chromaShift(const AVFrame& f)
{
    const auto at = f.chroma_location;
    const float x = at == AVCHROMA_LOC_CENTER || at == AVCHROMA_LOC_TOP || at == AVCHROMA_LOC_BOTTOM ? 0.f : 0.5f;
    const float y = at == AVCHROMA_LOC_TOPLEFT || at == AVCHROMA_LOC_TOP ? 0.5f : at == AVCHROMA_LOC_BOTTOMLEFT || at == AVCHROMA_LOC_BOTTOM ? -0.5f : 0.f;
    return {x / float(f.width), y / float(f.height)};
}

// ---- Getting a decoded picture into textures ----

#ifdef Q_OS_WIN

class Planes {
public:
    explicit Planes(QQuickWindow* window) : m_planes(window) {}
    bool load(FramePtr frame, Look& look)
    {
        const auto placed = m_planes.put(*frame);
        if (!placed) return false;
        look.planes = placed->planes;
        look.planar = placed->planar;
        look.within = placed->within;
        look.toRgb = colours(*frame, placed->scale);
        look.chromaShift = chromaShift(*frame) * QVector2D(placed->within.x(), placed->within.y());
        look.deep = placed->scale != 1;
        // The graphics card may still be reading the last picture when the next one is up.
        m_before = std::move(m_now);
        m_now = std::move(frame);
        return true;
    }

private:
    D3d11Planes m_planes;
    FramePtr m_now, m_before;
};

#else

class Planes {
public:
    explicit Planes(QQuickWindow* window) : m_window(window) {}

    ~Planes()
    {
        letGoOfCuda();
        for (auto*& t : m_wrapped) delete std::exchange(t, nullptr);
        if (auto* c = QOpenGLContext::currentContext()) c->functions()->glDeleteTextures(3, m_names.data());
    }

    // False when this driver cannot show such a picture.
    bool load(FramePtr frame, Look& look)
    {
        auto* context = QOpenGLContext::currentContext();
        if (!context) return false;
        auto* gl = context->extraFunctions();
        GLint bound = 0;
        gl->glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        if (!m_names[0]) {
            gl->glGenTextures(3, m_names.data());
            for (const GLuint n : m_names) {
                gl->glBindTexture(GL_TEXTURE_2D, n);
                for (const auto& [k, v] : {std::pair{GL_TEXTURE_MIN_FILTER, GL_LINEAR}, {GL_TEXTURE_MAG_FILTER, GL_LINEAR}, {GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE}, {GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE}}) gl->glTexParameteri(GL_TEXTURE_2D, GLenum(k), v);
            }
        }
        double scale = 1;
        const bool ok = put(gl, *frame, look, scale);
        while (gl->glGetError() != GL_NO_ERROR) {}
        gl->glBindTexture(GL_TEXTURE_2D, GLuint(bound));
        if (!ok) return false;

        const QSize size(frame->width, frame->height);
        if (size != m_size) {
            m_size = size;
            const QSize half((size.width() + 1) / 2, (size.height() + 1) / 2);
            for (std::size_t i = 0; i < 3; ++i) {
                delete m_wrapped[i];
                m_wrapped[i] = QNativeInterface::QSGOpenGLTexture::fromNative(m_names[i], m_window, i ? half : size);
                m_wrapped[i]->setFiltering(QSGTexture::Linear);
                m_wrapped[i]->setHorizontalWrapMode(QSGTexture::ClampToEdge);
                m_wrapped[i]->setVerticalWrapMode(QSGTexture::ClampToEdge);
            }
        }
        look.planes = {m_wrapped[0], m_wrapped[1], m_wrapped[look.planar ? 2 : 1]};
        look.toRgb = colours(*frame, scale);
        look.chromaShift = chromaShift(*frame);
        look.deep = scale != 1;
        // The graphics card may still be reading the last picture when the next one is up.
        m_before = std::move(m_now);
        m_now = std::move(frame);
        return true;
    }

private:
    bool put(QOpenGLExtraFunctions* gl, const AVFrame& f, Look& look, double& scale)
    {
        switch (f.format) {
        case AV_PIX_FMT_NV12:
        case AV_PIX_FMT_P010:
            look.planar = false;
            if (f.format == AV_PIX_FMT_P010) scale = 65535.0 / 65472.0;
            return upload(gl, f, 2, f.format == AV_PIX_FMT_P010);
        case AV_PIX_FMT_YUV420P:
        case AV_PIX_FMT_YUVJ420P:
            look.planar = true;
            return upload(gl, f, 3, false);
        case AV_PIX_FMT_YUV420P10:
            look.planar = true;
            scale = 65535.0 / 1023.0;
            return upload(gl, f, 3, true);
#ifdef Q_OS_LINUX
        case AV_PIX_FMT_DRM_PRIME:
            look.planar = false;
            return import(gl, f, scale);
        case AV_PIX_FMT_CUDA:
            look.planar = false;
            return copyCuda(gl, f, scale);
#endif
        default:
            qCWarning(pictureLog, "cannot draw %s", av_get_pix_fmt_name(AVPixelFormat(f.format)));
            return false;
        }
    }

    // Storage of the right size for a plane, made only when it changes.
    void hold(QOpenGLExtraFunctions* gl, std::size_t plane, QSize size, int channels, bool deep)
    {
        gl->glBindTexture(GL_TEXTURE_2D, m_names[plane]);
        const Storage want{size, channels, deep};
        if (m_storage[plane] == want) return;
        m_storage[plane] = want;
        const GLint inner = channels == 1 ? (deep ? 0x822A /* R16 */ : GL_R8) : (deep ? 0x822C /* RG16 */ : GL_RG8);
        gl->glTexImage2D(GL_TEXTURE_2D, 0, inner, size.width(), size.height(), 0, channels == 1 ? GL_RED : GL_RG, deep ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, nullptr);
    }

    bool upload(QOpenGLExtraFunctions* gl, const AVFrame& f, std::size_t planes, bool deep)
    {
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        for (std::size_t i = 0; i < planes; ++i) {
            const QSize size = i ? QSize((f.width + 1) / 2, (f.height + 1) / 2) : QSize(f.width, f.height);
            const int channels = planes == 2 && i ? 2 : 1;
            hold(gl, i, size, channels, deep);
            gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, f.linesize[i] / (channels * (deep ? 2 : 1)));
            gl->glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size.width(), size.height(), channels == 1 ? GL_RED : GL_RG, deep ? GL_UNSIGNED_SHORT : GL_UNSIGNED_BYTE, f.data[i]);
        }
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        return gl->glGetError() == GL_NO_ERROR;
    }

#ifdef Q_OS_LINUX
    // Points the textures at the decoder's own memory. Nothing is copied.
    bool import(QOpenGLExtraFunctions* gl, const AVFrame& f, double& scale)
    {
        static const auto create = reinterpret_cast<PFNEGLCREATEIMAGEKHRPROC>(eglGetProcAddress("eglCreateImageKHR"));
        static const auto destroy = reinterpret_cast<PFNEGLDESTROYIMAGEKHRPROC>(eglGetProcAddress("eglDestroyImageKHR"));
        using Target = void (*)(GLenum, void*);
        static const auto target = reinterpret_cast<Target>(eglGetProcAddress("glEGLImageTargetTexture2DOES"));
        const EGLDisplay display = eglGetCurrentDisplay();
        const auto* d = reinterpret_cast<const AVDRMFrameDescriptor*>(f.data[0]);
        if (!create || !destroy || !target || !display || !d) return false;
        // Some drivers list the two planes as two layers, others as one layer of two planes.
        struct Part {
            std::uint32_t format;
            const AVDRMPlaneDescriptor* plane;
        };
        std::array<Part, 2> parts{};
        if (d->nb_layers == 2) {
            parts = {{{d->layers[0].format, &d->layers[0].planes[0]}, {d->layers[1].format, &d->layers[1].planes[0]}}};
        } else if (d->nb_layers == 1 && d->layers[0].nb_planes == 2) {
            const bool deep = d->layers[0].format == DRM_FORMAT_P010;
            if (!deep && d->layers[0].format != DRM_FORMAT_NV12) return false;
            parts = {{{deep ? DRM_FORMAT_R16 : DRM_FORMAT_R8, &d->layers[0].planes[0]}, {deep ? DRM_FORMAT_GR1616 : DRM_FORMAT_GR88, &d->layers[0].planes[1]}}};
        } else {
            return false;
        }
        if (parts[0].format == DRM_FORMAT_R16) scale = 65535.0 / 65472.0;
        const bool modifiers = hardware::graphics().modifiers;
        for (std::size_t i = 0; i < 2; ++i) {
            const auto& p = *parts[i].plane;
            const auto& object = d->objects[p.object_index];
            const int width = i ? (f.width + 1) / 2 : f.width, height = i ? (f.height + 1) / 2 : f.height;
            std::array<EGLint, 24> a{};
            std::size_t n = 0;
            const auto set = [&](EGLint k, EGLint v) {
                a[n++] = k;
                a[n++] = v;
            };
            set(EGL_WIDTH, width);
            set(EGL_HEIGHT, height);
            set(EGL_LINUX_DRM_FOURCC_EXT, EGLint(parts[i].format));
            set(EGL_DMA_BUF_PLANE0_FD_EXT, object.fd);
            set(EGL_DMA_BUF_PLANE0_OFFSET_EXT, EGLint(p.offset));
            set(EGL_DMA_BUF_PLANE0_PITCH_EXT, EGLint(p.pitch));
            // Laid out in tiles and no way to say so: it would be drawn as noise.
            if (!modifiers && object.format_modifier != DRM_FORMAT_MOD_INVALID && object.format_modifier != DRM_FORMAT_MOD_LINEAR) return false;
            if (object.format_modifier != DRM_FORMAT_MOD_INVALID && modifiers) {
                set(EGL_DMA_BUF_PLANE0_MODIFIER_LO_EXT, EGLint(object.format_modifier & 0xffffffff));
                set(EGL_DMA_BUF_PLANE0_MODIFIER_HI_EXT, EGLint(object.format_modifier >> 32));
            }
            a[n] = EGL_NONE;
            const EGLImageKHR image = create(display, EGL_NO_CONTEXT, EGL_LINUX_DMA_BUF_EXT, nullptr, a.data());
            if (image == EGL_NO_IMAGE_KHR) {
                qCInfo(pictureLog, "the driver would not take plane %zu (0x%x)", i, unsigned(eglGetError()));
                return false;
            }
            gl->glBindTexture(GL_TEXTURE_2D, m_names[i]);
            target(GL_TEXTURE_2D, image);
            m_storage[i] = {};
            // The texture keeps what it needs of the image.
            destroy(display, image);
            if (gl->glGetError() != GL_NO_ERROR) return false;
        }
        return true;
    }

    // NVIDIA's decoder leaves pictures in its own memory. One copy on the card brings them over.
    bool copyCuda(QOpenGLExtraFunctions* gl, const AVFrame& f, double& scale)
    {
        const auto* frames = reinterpret_cast<const AVHWFramesContext*>(f.hw_frames_ctx ? f.hw_frames_ctx->data : nullptr);
        if (!frames || (!m_cuda && cuda_load_functions(&m_cuda, nullptr) != 0)) return false;
        const bool deep = frames->sw_format == AV_PIX_FMT_P010;
        if (deep) scale = 65535.0 / 65472.0;
        const auto context = static_cast<const AVCUDADeviceContext*>(frames->device_ctx->hwctx)->cuda_ctx;
        if (m_device && context != m_context) letGoOfCuda();
        if (m_cuda->cuCtxPushCurrent(context) != CUDA_SUCCESS) return false;
        if (!m_device) {
            m_device = av_buffer_ref(frames->device_ref);
            m_context = context;
        }
        bool ok = true;
        for (std::size_t i = 0; i < 2 && ok; ++i) {
            const QSize size = i ? QSize((f.width + 1) / 2, (f.height + 1) / 2) : QSize(f.width, f.height);
            const Storage before = m_storage[i];
            if (m_resources[i] && !(before == Storage{size, i ? 2 : 1, deep})) m_cuda->cuGraphicsUnregisterResource(std::exchange(m_resources[i], nullptr));
            hold(gl, i, size, i ? 2 : 1, deep);
            ok = m_resources[i] || m_cuda->cuGraphicsGLRegisterImage(&m_resources[i], m_names[i], GL_TEXTURE_2D, CU_GRAPHICS_REGISTER_FLAGS_WRITE_DISCARD) == CUDA_SUCCESS;
        }
        if (ok) ok = m_cuda->cuGraphicsMapResources(2, m_resources.data(), nullptr) == CUDA_SUCCESS;
        if (ok) {
            for (std::size_t i = 0; i < 2 && ok; ++i) {
                CUarray array = nullptr;
                ok = m_cuda->cuGraphicsSubResourceGetMappedArray(&array, m_resources[i], 0, 0) == CUDA_SUCCESS;
                CUDA_MEMCPY2D copy{};
                copy.srcMemoryType = CU_MEMORYTYPE_DEVICE;
                copy.srcDevice = CUdeviceptr(f.data[i]);
                copy.srcPitch = std::size_t(f.linesize[i]);
                copy.dstMemoryType = CU_MEMORYTYPE_ARRAY;
                copy.dstArray = array;
                copy.WidthInBytes = std::size_t(i ? (f.width + 1) / 2 * 2 : f.width) * (deep ? 2 : 1);
                copy.Height = std::size_t(i ? (f.height + 1) / 2 : f.height);
                if (ok) ok = m_cuda->cuMemcpy2DAsync(&copy, nullptr) == CUDA_SUCCESS;
            }
            m_cuda->cuGraphicsUnmapResources(2, m_resources.data(), nullptr);
        }
        CUcontext gone = nullptr;
        m_cuda->cuCtxPopCurrent(&gone);
        return ok;
    }
#endif

    void letGoOfCuda()
    {
#ifdef Q_OS_LINUX
        if (!m_cuda) return;
        if (m_device && m_cuda->cuCtxPushCurrent(m_context) == CUDA_SUCCESS) {
            for (auto& r : m_resources) if (r) m_cuda->cuGraphicsUnregisterResource(std::exchange(r, nullptr));
            CUcontext gone = nullptr;
            m_cuda->cuCtxPopCurrent(&gone);
        }
        // Pictures go before the device they live on.
        m_before.reset();
        m_now.reset();
        av_buffer_unref(&m_device);
        m_context = nullptr;
        cuda_free_functions(&m_cuda);
#endif
    }

    struct Storage {
        QSize size;
        int channels = 0;
        bool deep = false;
        bool operator==(const Storage&) const = default;
    };

    QQuickWindow* m_window;
    std::array<GLuint, 3> m_names{};
    std::array<QSGTexture*, 3> m_wrapped{};
    std::array<Storage, 3> m_storage{};
    QSize m_size;
#ifdef Q_OS_LINUX
    CudaFunctions* m_cuda = nullptr;
    CUcontext m_context = nullptr;
    AVBufferRef* m_device = nullptr;
    std::array<CUgraphicsResource, 2> m_resources{};
#endif
    FramePtr m_now, m_before;
};

#endif

class PictureNode final : public QSGGeometryNode {
public:
    PictureNode(QQuickWindow* window, std::shared_ptr<PictureFeed> feed, std::shared_ptr<PictureLine> line)
        : m_window(window), m_feed(std::move(feed)), m_line(std::move(line)), m_planes(window), m_hdrWindow(HdrWindow::of(window)), m_generation(m_feed->generation()), m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        m_geometry.setDrawingMode(QSGGeometry::DrawTriangleStrip);
        setGeometry(&m_geometry);
        setMaterial(&m_plain);
        // Once a frame, and before glass copies what is under it. Its copies draw this node as well.
        m_drawing = QObject::connect(window, &QQuickWindow::beforeRendering, window, [this] { fetch(); }, Qt::DirectConnection);
        // On Wayland a drawn frame waits here until the one before it has left. Elsewhere this time
        // holds other things as well and says nothing.
        if (!QGuiApplication::platformName().startsWith(u"wayland")) return;
        m_drawn = QObject::connect(window, &QQuickWindow::afterRendering, window, [this] { m_drawnAt = PictureFeed::Clock::now(); }, Qt::DirectConnection);
        m_swapped = QObject::connect(window, &QQuickWindow::frameSwapped, window, [this] { handedOver(); }, Qt::DirectConnection);
    }
    ~PictureNode() override
    {
        for (auto& c : {m_drawing, m_drawn, m_swapped}) QObject::disconnect(c);
        m_line->generation = -1;
        m_line->asked = false; // whatever was on its way to this node will not come
    }

    int generation() const { return m_generation; }

    void setRect(const QRectF& r)
    {
        if (r == m_rect) return;
        m_rect = r;
        treat();
        QSGGeometry::updateTexturedRectGeometry(&m_geometry, r, {0, 0, 1, 1});
        markDirty(DirtyGeometry);
    }

    void setTreatment(bool fine, float crisp, bool close, const Treatment& treatment, float corner)
    {
        m_fine = fine;
        m_close = close;
        m_crisp = crisp;
        const float moved = m_look.treatment.shape.w();
        const QVector4D level = m_look.treatment.level;
        m_look.treatment = treatment;
        m_look.treatment.level = level;
        m_look.treatment.shape = QVector4D(float(m_rect.width()), float(m_rect.height()), corner, treatment.shade.z() > 0 ? moved : 0);
        if (treatment.copies != m_copies) m_stale = true;
        m_copies = treatment.copies;
        const bool filtered = treatment.any || corner > 0;
        if (filtered && !m_small) m_small = std::make_unique<SmallPictures>(m_window);
        if (filtered) m_look.small = m_small->textures();
        m_filtered.setFlag(QSGMaterial::Blending, corner > 0);
        if (auto* wanted = filtered ? &m_filtered : &m_plain; material() != wanted) setMaterial(wanted);
        treat();
    }

    void setHdr(bool on) { m_hdr = on; }

    // False when this machine cannot draw it.
    bool load(FramePtr frame)
    {
        const bool hdr = isHdr(*frame);
        const int width = frame->width, height = frame->height;
        const bool full = frame->color_range == AVCOL_RANGE_JPEG;
        if (!m_planes.load(std::move(frame), m_look)) return false;
        m_look.treatment.level = levelOf(m_look.toRgb, full);
        // Grain moves with every picture. The noise against bands stays where it is.
        if (m_look.treatment.shade.z() > 0) m_look.treatment.shape.setW(std::fmod(m_look.treatment.shape.w() + 17.3f, 1000.f));
        m_look.hdr = hdr;
        m_stale = true;
        m_failures = 0;
#ifdef Q_OS_WIN
        m_size = {width, height}; // a new texture can be of another size around the same picture
        treat();
#else
        if (m_size != QSize(width, height) || m_deep != m_look.deep) {
            m_size = {width, height};
            m_deep = m_look.deep;
            treat();
        }
#endif
        markDirty(DirtyMaterial);
        m_feed->shown();
        const bool wider = m_line->width.exchange(width) != width, higher = m_line->height.exchange(height) != height;
        if (wider || higher) m_feed->tell();
        return true;
    }

private:
    // On the render thread, right before the window is drawn, so the picture is the newest there is.
    void fetch()
    {
        const QSGNode* top = this;
        while (top->parent()) top = top->parent();
        if (top->type() != RootNodeType) return; // out of sight
        if (m_generation == m_feed->generation()) {
            m_line->asked = true; // the picture that is waited for is in this frame and needs no other
            m_feed->await();
        }
        m_line->asked = false;
        renew();
        // The window follows the picture that is in it.
        const bool through = m_look.hdr && m_hdr && m_hdrWindow && m_hdrWindow->ready();
        if (through) m_hdrWindow->expect();
        if (std::exchange(m_look.through, through) != through) markDirty(DirtyMaterial);
        if (m_copies && m_stale) copy();
    }

    void renew()
    {
        if (m_generation != m_feed->generation()) return; // the item is about to replace this node
        bool more = false;
        FramePtr next = m_feed->take(more);
        m_fresh = bool(next);
        if (next && !load(std::move(next)) && ++m_failures >= 3) {
            m_failures = 0;
            m_feed->refuse();
        }
        if (more && !m_line->asked.exchange(true)) m_window->update();
    }

    void handedOver()
    {
        const auto now = PictureFeed::Clock::now();
        if (m_generation != m_feed->generation()) return;
        if (m_feed->handedOver(std::exchange(m_fresh, false), std::chrono::duration<double, std::milli>(now - m_drawnAt).count(), now))
            qCInfo(pictureLog).noquote() << QStringLiteral("each picture waited %1 ms for the one before it, so one was left out").arg(m_feed->stoodMs(), 0, 'f', 1);
    }

    void copy()
    {
        std::array<char, PlainBytes + TreatmentBytes> numbers{};
        put(numbers.data(), m_look, 1, true);
        const bool made = m_small->make(m_copies, {m_look.planes, m_size, numbers.data(), int(numbers.size()), reinterpret_cast<const float*>(&m_look.treatment.level)});
        m_look.small = m_small->textures();
        m_stale = !made;
        if (made) return;
        // A card that cannot make them does without what needs them.
        m_look.treatment.wide = {};
        m_look.treatment.tilt.setX(0);
    }

    void treat()
    {
        if (m_size.isEmpty()) return;
        auto& look = m_look;
        const QSizeF drawn = m_rect.size() * m_window->effectiveDevicePixelRatio();
        const bool same = std::abs(drawn.width() - m_size.width()) < 1 && std::abs(drawn.height() - m_size.height()) < 1;
#ifdef Q_OS_WIN
        const QVector2D dot{look.within.z(), look.within.w()};
#else
        const QVector2D dot{1.f / float(m_size.width()), 1.f / float(m_size.height())};
#endif
        const int bits = m_window->format().redBufferSize();
        const float step = bits < 10 ? 1.f / 255 : 1.f / 1023;
        look.finish = {look.deep && bits < 10 ? 1.f / 255 : 0.f, m_close ? 24.f : 0.f, 0, same && !m_crisp && look.treatment.shape.z() == 0 ? 1.f : 0.f};
        // Filters come out between the window's steps, whatever the picture has.
        if (look.treatment.any) look.finish.setX(step), look.finish.setZ(look.deep ? 1.f / 1023 : 1.f / 255);
        look.detail = {dot.x(), dot.y(), m_crisp, m_fine && !same && drawn.width() > m_size.width() ? 1.f : 0.f};
        markDirty(DirtyMaterial);
    }

    QQuickWindow* m_window;
    QMetaObject::Connection m_drawing, m_drawn, m_swapped;
    PictureFeed::Clock::time_point m_drawnAt{};
    bool m_fresh = false; // there is a new picture in this frame
    std::shared_ptr<PictureFeed> m_feed;
    std::shared_ptr<PictureLine> m_line;
    Planes m_planes;
    Look m_look;
    HdrWindow* const m_hdrWindow;
    bool m_hdr = false;
    PictureMaterial m_plain{&m_look, false}, m_filtered{&m_look, true};
    std::unique_ptr<SmallPictures> m_small;
    int m_copies = 0;
    bool m_stale = true; // the small copies are not of this picture
    const int m_generation;
    int m_failures = 0;
    bool m_fine = false, m_close = true;
    float m_crisp = 0;
    bool m_deep = false;
    QSize m_size; // the stream's
    QSGGeometry m_geometry;
    QRectF m_rect;
};

// Draws nothing, with everything a picture with filters is drawn with, so that the graphics driver
// has it ready before anyone asks for it.
class Warmer final : public QQuickItem {
public:
    explicit Warmer(QQuickItem* parent) : QQuickItem(parent) { setFlag(ItemHasContents); }

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override
    {
        if (old) return old;
        connect(window(), &QQuickWindow::frameSwapped, this, &QObject::deleteLater, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        return new Node(window());
    }

private:
    struct Node final : QSGNode {
        explicit Node(QQuickWindow* window) : small(window), empty(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
        {
            look.planes.fill(small.nothing());
            look.small = small.textures();
            empty.setDrawingMode(QSGGeometry::DrawTriangleStrip);
            QSGGeometry::updateTexturedRectGeometry(&empty, {}, {});
            round.setFlag(QSGMaterial::Blending);
            for (auto [node, material] : {std::pair{&first, &square}, {&second, &round}}) {
                node->setGeometry(&empty);
                node->setMaterial(material);
                node->setFlag(OwnedByParent, false);
                appendChildNode(node);
            }
            setFlag(UsePreprocess);
        }
        void preprocess() override { small.prepare(); }

        SmallPictures small;
        Look look;
        PictureMaterial square{&look, true}, round{&look, true};
        QSGGeometry empty;
        QSGGeometryNode first, second;
    };
};

} // namespace

// ---- The item ----

StreamPicture::StreamPicture(QQuickItem* parent) : QQuickItem(parent), m_line(std::make_shared<PictureLine>()) { setFlag(ItemHasContents); }

StreamPicture::~StreamPicture()
{
    if (m_feed) m_feed->setWake({});
}

void StreamPicture::setPlayer(Player* p)
{
    if (p == m_player) return;
    if (m_feed) m_feed->setWake({});
    m_player = p;
    m_feed = p ? p->feed() : nullptr;
    if (m_feed) {
        // One request at a time: a stream at 240 must not fill anyone's queue. The first picture of
        // a stream needs a node, and only the interface can give it one.
        m_feed->setWake([this, line = m_line, feed = m_feed.get()] {
            const bool direct = line->generation == feed->generation() && line->window;
            if (line->asked.exchange(true)) return;
            if (direct) line->window.load()->scheduleRenderJob(new DrawJob(line->window, line), QQuickWindow::NoStage);
            else QMetaObject::invokeMethod(this, [this] {
                m_line->asked = false;
                update();
            }, Qt::QueuedConnection);
        }, [this] {
            QMetaObject::invokeMethod(this, [this] {
                m_streamSize = {m_line->width, m_line->height};
                m_picture = {};
                fit();
            }, Qt::QueuedConnection);
        });
    }
    emit playerChanged();
    update();
}

void StreamPicture::setFine(bool on)
{
    if (on == m_fine) return;
    m_fine = on;
    emit treatmentChanged();
    update();
}

void StreamPicture::setClose(bool on)
{
    if (on == m_close) return;
    m_close = on;
    emit treatmentChanged();
    update();
}

void StreamPicture::setCrisp(double amount)
{
    if (amount == m_crisp) return;
    m_crisp = amount;
    emit treatmentChanged();
    update();
}

void StreamPicture::setFilters(Filters* filters)
{
    if (filters == m_filters) return;
    if (m_filters) disconnect(m_filters, nullptr, this, nullptr);
    m_filters = filters;
    if (filters) connect(filters, &Filters::changed, this, &QQuickItem::update);
    emit treatmentChanged();
    update();
}

void StreamPicture::setCorner(double radius)
{
    if (radius == m_corner) return;
    m_corner = radius;
    emit treatmentChanged();
    update();
}

void StreamPicture::setHdr(bool on)
{
    if (on == m_hdr) return;
    m_hdr = on;
    emit treatmentChanged();
    update();
}

void StreamPicture::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size()) fit();
}

void StreamPicture::itemChange(ItemChange change, const ItemChangeData& data)
{
    if (change == ItemVisibleHasChanged) {
        if (!data.boolValue) m_hidden = true;
        else update();
    }
    if (change == ItemSceneChange) {
        disconnect(m_shown);
        // What came while the window was away may have been asked for in vain.
        if (data.window) m_shown = connect(data.window, &QWindow::visibleChanged, this, [this](bool visible) {
            if (!visible) return;
            m_line->asked = false;
            update();
        });
    }
    QQuickItem::itemChange(change, data);
}

void StreamPicture::warm()
{
    if (!std::exchange(m_warm, true)) new Warmer(this);
}

void StreamPicture::fit()
{
    const QSizeF size = m_streamSize.isEmpty() ? QSizeF(16, 9) : QSizeF(m_streamSize);
    const QSizeF fitted = size.scaled(this->size(), Qt::KeepAspectRatio);
    // Whole pixels, so a picture as large as the window is shown dot for dot.
    const double dpr = window() ? window()->effectiveDevicePixelRatio() : 1;
    const auto whole = [dpr](double v) { return std::round(v * dpr) / dpr; };
    const QRectF rect(whole((width() - fitted.width()) / 2), whole((height() - fitted.height()) / 2), whole(fitted.width()), whole(fitted.height()));
    if (rect == m_picture) return;
    m_picture = rect;
    emit pictureChanged();
    update();
}

// Makes the node when a stream has its first picture. From then on the node fetches them itself.
QSGNode* StreamPicture::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    m_line->asked = false;
    m_line->window = QThread::currentThread() != thread() ? window() : nullptr;
    if (m_line->window && std::exchange(m_hurried, QThread::currentThread()) != QThread::currentThread()) hurryThread(); // it draws the game now
    auto* node = static_cast<PictureNode*>(old);
    const bool over = !m_feed || (node && node->generation() != m_feed->generation());
    // The last picture of a stream that is over stays up until it has been out of sight or the next
    // stream has one, so that a page can fade in over it.
    if (node && over && (m_hidden || !m_feed)) delete std::exchange(node, nullptr);
    m_hidden = false;
    if (!m_feed) return nullptr;
    if (!node || over) {
        bool more = false;
        if (FramePtr first = m_feed->take(more)) {
            auto* made = new PictureNode(window(), m_feed, m_line);
            if (made->load(std::move(first))) {
                m_failures = 0;
                delete std::exchange(node, made);
                m_line->generation = made->generation();
            } else {
                delete made;
                if (++m_failures >= 3) {
                    m_failures = 0;
                    m_feed->refuse();
                }
            }
        }
    }
    if (node) {
        node->setRect(m_picture);
        node->setHdr(m_hdr);
        node->setTreatment(m_fine, float(m_crisp), m_close, m_filters ? treatment(m_filters->active()) : Treatment{}, float(std::min(m_corner, std::min(m_picture.width(), m_picture.height()) / 2)));
        node->markDirty(QSGNode::DirtyMaterial); // so that it is drawn, and fetches what is waiting
    }
    return node;
}

Graphics StreamPicture::describe(QQuickWindow* window)
{
    Graphics g;
#ifdef Q_OS_WIN
    using Microsoft::WRL::ComPtr;
    auto* device = static_cast<ID3D11Device*>(window->rendererInterface()->getResource(window, QSGRendererInterface::DeviceResource));
    if (!device) return g;
    // The decoder works on the same device from its own thread.
    ComPtr<ID3D11Multithread> threads;
    if (auto* context = static_cast<ID3D11DeviceContext*>(window->rendererInterface()->getResource(window, QSGRendererInterface::DeviceContextResource)); context && SUCCEEDED(context->QueryInterface(IID_PPV_ARGS(&threads)))) threads->SetMultithreadProtected(TRUE);
    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    ComPtr<IDXGIAdapter1> card;
    DXGI_ADAPTER_DESC1 about{};
    if (SUCCEEDED(device->QueryInterface(IID_PPV_ARGS(&dxgi))) && SUCCEEDED(dxgi->GetAdapter(&adapter)) && SUCCEEDED(adapter.As(&card)) && SUCCEEDED(card->GetDesc1(&about))) {
        g.name = QString::fromWCharArray(about.Description);
        g.nvidia = about.VendorId == 0x10de;
        g.software = about.Flags & DXGI_ADAPTER_FLAG_SOFTWARE || about.VendorId == 0x1414;
        g.dmabuf = about.VendorId == 0x8086 && !g.software;
    }
    qCInfo(pictureLog).noquote() << g.name << "drawn in place" << g.dmabuf;
    hardware::setDevice(device);
#else
    auto* context = static_cast<QOpenGLContext*>(window->rendererInterface()->getResource(window, QSGRendererInterface::OpenGLContextResource));
    if (context) {
        auto* gl = context->functions();
        const QByteArray vendor(reinterpret_cast<const char*>(gl->glGetString(GL_VENDOR))), renderer(reinterpret_cast<const char*>(gl->glGetString(GL_RENDERER)));
        g.name = QString::fromUtf8(renderer);
        g.nvidia = vendor.contains("NVIDIA");
        g.software = renderer.contains("llvmpipe") || renderer.contains("softpipe") || renderer.contains("SWR");
#ifdef Q_OS_LINUX
        const EGLDisplay display = eglGetCurrentDisplay();
        if (display != EGL_NO_DISPLAY) {
            const QByteArray extensions(eglQueryString(display, EGL_EXTENSIONS));
            g.dmabuf = !g.software && extensions.contains("EGL_EXT_image_dma_buf_import") && (context->hasExtension("GL_OES_EGL_image") || context->hasExtension("GL_EXT_EGL_image_storage"));
            g.modifiers = extensions.contains("EGL_EXT_image_dma_buf_import_modifiers");
            const auto queryDisplay = reinterpret_cast<PFNEGLQUERYDISPLAYATTRIBEXTPROC>(eglGetProcAddress("eglQueryDisplayAttribEXT"));
            const auto queryDevice = reinterpret_cast<PFNEGLQUERYDEVICESTRINGEXTPROC>(eglGetProcAddress("eglQueryDeviceStringEXT"));
            EGLAttrib device = 0;
            if (queryDisplay && queryDevice && queryDisplay(display, EGL_DEVICE_EXT, &device) && device) {
                g.renderNode = QString::fromUtf8(queryDevice(reinterpret_cast<EGLDeviceEXT>(device), EGL_DRM_RENDER_NODE_FILE_EXT));
            }
            eglGetError();
        }
#endif
        qCInfo(pictureLog).noquote() << vendor << renderer << "dma-buf" << g.dmabuf << "node" << g.renderNode << "bits" << window->format().redBufferSize();
    }
#endif
    hardware::describe(g);
    return g;
}

} // namespace kumori
