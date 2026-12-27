#include "ui/StreamPicture.h"

#include "app/Player.h"
#include "stream/media/Hardware.h"
#include "stream/Trial.h"
#include "stream/media/PictureFeed.h"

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

// ---- The material: three planes and the numbers that turn them into colour ----

struct Look {
    std::array<QSGTexture*, 3> planes{};
    QMatrix4x4 toRgb;
    QVector2D chromaShift;
    bool planar = false;
    QVector4D detail, finish; // see the shader
    bool deep = false; // ten bits
    QVector4D within{1, 1, 0, 0}; // the part of the textures the picture fills, and the size of one dot
};

class PictureShader final : public QSGMaterialShader {
public:
    PictureShader()
    {
        setShaderFileName(VertexStage, u":/shaders/picture.vert.qsb"_s);
#ifdef Q_OS_WIN
        // Direct3D decoders keep their pictures in one texture of many layers.
        setShaderFileName(FragmentStage, u":/shaders/picture-layer.frag.qsb"_s);
#else
        setShaderFileName(FragmentStage, u":/shaders/picture.frag.qsb"_s);
#endif
    }
    bool updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*) override;
    void updateSampledImage(RenderState& state, int binding, QSGTexture** texture, QSGMaterial* material, QSGMaterial*) override;
};

class PictureMaterial final : public QSGMaterial {
public:
    PictureMaterial() { setFlag(NoBatching); }
    QSGMaterialType* type() const override
    {
        static QSGMaterialType t;
        return &t;
    }
    QSGMaterialShader* createShader(QSGRendererInterface::RenderMode) const override { return new PictureShader; }
    int compare(const QSGMaterial* other) const override { return this < other ? -1 : this > other ? 1 : 0; }
    Look look;
};

bool PictureShader::updateUniformData(RenderState& state, QSGMaterial* material, QSGMaterial*)
{
    const auto& look = static_cast<PictureMaterial*>(material)->look;
    char* data = state.uniformData()->data();
    if (state.isMatrixDirty()) std::memcpy(data, state.combinedMatrix().constData(), 64);
    std::memcpy(data + 64, look.toRgb.constData(), 64);
    const float rest[4] = {look.chromaShift.x(), look.chromaShift.y(), state.opacity(), look.planar ? 1.f : 0.f};
    std::memcpy(data + 128, rest, sizeof(rest));
#ifdef Q_OS_WIN
    std::memcpy(data + 144, &look.within, sizeof(look.within));
    std::memcpy(data + 160, &look.detail, sizeof(look.detail));
    std::memcpy(data + 176, &look.finish, sizeof(look.finish));
#else
    std::memcpy(data + 144, &look.detail, sizeof(look.detail));
    std::memcpy(data + 160, &look.finish, sizeof(look.finish));
#endif
    return true;
}

void PictureShader::updateSampledImage(RenderState&, int binding, QSGTexture** texture, QSGMaterial* material, QSGMaterial*)
{
    if (binding < 1 || binding > 3) return;
    *texture = static_cast<PictureMaterial*>(material)->look.planes[std::size_t(binding - 1)];
}

// Colour as the rig says it was made. Streams that do not say are BT.709 in the limited range.
// `scale` makes what the texture gives a part of the largest value. Only ten bits need one.
QMatrix4x4 colours(const AVFrame& f, double scale)
{
    float kr = 0.2126f, kb = 0.0722f;
    if (f.colorspace == AVCOL_SPC_BT470BG || f.colorspace == AVCOL_SPC_SMPTE170M) kr = 0.299f, kb = 0.114f;
    else if (f.colorspace == AVCOL_SPC_BT2020_NCL || f.colorspace == AVCOL_SPC_BT2020_CL) kr = 0.2627f, kb = 0.0593f;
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
        : m_window(window), m_feed(std::move(feed)), m_line(std::move(line)), m_planes(window), m_generation(m_feed->generation()), m_geometry(QSGGeometry::defaultAttributes_TexturedPoint2D(), 4)
    {
        m_geometry.setDrawingMode(QSGGeometry::DrawTriangleStrip);
        setGeometry(&m_geometry);
        setMaterial(&m_material);
        setFlag(UsePreprocess);
    }
    ~PictureNode() override { m_line->generation = -1; }

    int generation() const { return m_generation; }

    void setRect(const QRectF& r)
    {
        if (r == m_rect) return;
        m_rect = r;
        treat();
        QSGGeometry::updateTexturedRectGeometry(&m_geometry, r, {0, 0, 1, 1});
        markDirty(DirtyGeometry);
    }

    void setTreatment(bool fine, float crisp, bool close)
    {
        m_fine = fine;
        m_close = close;
        m_crisp = crisp;
        treat();
    }

    // False when this machine cannot draw it.
    bool load(FramePtr frame)
    {
        const int width = frame->width, height = frame->height;
        if (!m_planes.load(std::move(frame), m_material.look)) return false;
        m_failures = 0;
#ifdef Q_OS_WIN
        m_size = {width, height}; // a new texture can be of another size around the same picture
        treat();
#else
        if (m_size != QSize(width, height) || m_deep != m_material.look.deep) {
            m_size = {width, height};
            m_deep = m_material.look.deep;
            treat();
        }
#endif
        markDirty(DirtyMaterial);
        m_feed->shown();
        const bool wider = m_line->width.exchange(width) != width, higher = m_line->height.exchange(height) != height;
        if (wider || higher) m_feed->tell();
        return true;
    }

    // On the render thread, right before the window is drawn, so the picture is the newest there is.
    void preprocess() override
    {
        if (m_generation != m_feed->generation()) return; // the item is about to replace this node
        m_line->asked = false;
        bool more = false;
        FramePtr next = m_feed->take(more);
        if (next && !load(std::move(next)) && ++m_failures >= 3) {
            m_failures = 0;
            m_feed->refuse();
        }
        if (more && !m_line->asked.exchange(true)) m_window->update();
    }

private:
    void treat()
    {
        if (m_size.isEmpty()) return;
        auto& look = m_material.look;
        const QSizeF drawn = m_rect.size() * m_window->effectiveDevicePixelRatio();
        const bool same = std::abs(drawn.width() - m_size.width()) < 1 && std::abs(drawn.height() - m_size.height()) < 1;
#ifdef Q_OS_WIN
        const QVector2D dot{look.within.z(), look.within.w()};
#else
        const QVector2D dot{1.f / float(m_size.width()), 1.f / float(m_size.height())};
#endif
        const int bits = m_window->format().redBufferSize();
        look.finish = {look.deep && bits < 10 ? 1.f / 255 : 0.f, m_close && trial("colour") ? 24.f : 0.f, 0, 0};
        look.detail = {dot.x(), dot.y(), m_crisp, m_fine && !same && drawn.width() > m_size.width() ? 1.f : 0.f};
        markDirty(DirtyMaterial);
    }

    QQuickWindow* m_window;
    std::shared_ptr<PictureFeed> m_feed;
    std::shared_ptr<PictureLine> m_line;
    Planes m_planes;
    PictureMaterial m_material;
    const int m_generation;
    int m_failures = 0;
    bool m_fine = false, m_close = true;
    float m_crisp = 0;
    bool m_deep = false;
    QSize m_size; // the stream's
    QSGGeometry m_geometry;
    QRectF m_rect;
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
            if (line->asked.exchange(true) && direct) return;
            if (direct) line->window.load()->scheduleRenderJob(new DrawJob(line->window, line), QQuickWindow::NoStage);
            else QMetaObject::invokeMethod(this, [this] { update(); }, Qt::QueuedConnection);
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
    m_filters = filters;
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
    QQuickItem::itemChange(change, data);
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
        node->setTreatment(m_fine, float(m_crisp), m_close);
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
