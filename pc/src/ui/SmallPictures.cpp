#include "ui/SmallPictures.h"

#include <QFile>
#include <QLoggingCategory>
#include <QMatrix4x4>
#include <QQuickWindow>
#include <rhi/qrhi.h>

#include <cstring>
#include <utility>

namespace kumori {

using namespace Qt::StringLiterals;

Q_LOGGING_CATEGORY(smallLog, "kumori.picture.small")

namespace {

// Qt may still be drawing with one that is no longer wanted.
struct Later {
    void operator()(QRhiResource* r) const { r->deleteLater(); }
};
template <typename T> using Owned = std::unique_ptr<T, Later>;

QShader shader(const QString& name)
{
    QFile file(u":/shaders/"_s + name + u".qsb"_s);
    return file.open(QIODevice::ReadOnly) ? QShader::fromSerialized(file.readAll()) : QShader();
}

struct SpreadNumbers {
    float matrix[16], toRgb[16], level[4], reach[4], kind[4];
};

// What the window draws from. The texture stays ours.
class Shown final : public QSGTexture {
public:
    explicit Shown(QRhiTexture* texture) : m_texture(texture)
    {
        setFiltering(Linear);
        setHorizontalWrapMode(ClampToEdge);
        setVerticalWrapMode(ClampToEdge);
    }
    qint64 comparisonKey() const override { return qint64(m_texture); }
    QRhiTexture* rhiTexture() const override { return m_texture; }
    QSize textureSize() const override { return m_texture->pixelSize(); }
    bool hasAlphaChannel() const override { return false; }
    bool hasMipmaps() const override { return false; }

private:
    QRhiTexture* m_texture;
};

struct Target {
    Owned<QRhiTexture> texture;
    Owned<QRhiTextureRenderTarget> target;
    std::unique_ptr<QSGTexture> shown;
};

// One spreading of a small picture into another.
struct Spread {
    int from, to;
    float kind;
};

enum { Near, Lines, Around, Far, GlowOne, GlowTwo, Targets };
constexpr int Part[Targets] = {4, 8, 8, 8, 16, 16}; // of the picture's size
constexpr Spread Spreads[] = {{Near, Lines, 1}, {Lines, Around, 0}, {Near, Far, 0}, {Near, GlowOne, 2}, {GlowOne, GlowTwo, 0}, {GlowTwo, GlowOne, 0}};
constexpr int SpreadFor[] = {SmallPictures::Soft, SmallPictures::Soft, SmallPictures::Blur, SmallPictures::Glow, SmallPictures::Glow, SmallPictures::Glow};
constexpr std::size_t Count = std::size(Spreads);
constexpr int NumbersMost = 512;

} // namespace

struct SmallPictures::Parts {
    QQuickWindow* window;
    QRhi* rhi;
    bool able = false, ready = false;
    Owned<QRhiRenderPassDescriptor> pass;
    Owned<QRhiBuffer> square, numbers, spreadNumbers;
    Owned<QRhiSampler> sampler;
    Owned<QRhiTexture> black, blackPlane;
    std::unique_ptr<QSGTexture> blackShown, planeShown;
    std::array<Target, Targets> targets;
    std::array<QRhiTexture*, 3> bound{};
    Owned<QRhiShaderResourceBindings> smallBindings;
    std::array<Owned<QRhiShaderResourceBindings>, Count> spreadBindings;
    Owned<QRhiGraphicsPipeline> small, spread;
    std::array<QSGTexture*, 4> shown{};
    QSize size;
    quint32 stride = 0;
    bool filled = false;

    explicit Parts(QQuickWindow* w) : window(w), rhi(w->rhi())
    {
        if (!rhi) return;
        able = rhi->isTextureFormatSupported(QRhiTexture::RGB10A2, QRhiTexture::RenderTarget);
        black.reset(rhi->newTexture(QRhiTexture::RGBA8, {1, 1}));
#ifdef Q_OS_WIN
        blackPlane.reset(rhi->newTextureArray(QRhiTexture::RGBA8, 1, {1, 1}));
#else
        blackPlane.reset(rhi->newTexture(QRhiTexture::RGBA8, {1, 1}));
#endif
        if (!black->create() || !blackPlane->create()) {
            able = false;
            return;
        }
        blackShown = std::make_unique<Shown>(black.get());
        planeShown = std::make_unique<Shown>(blackPlane.get());
        shown.fill(blackShown.get());
    }

    QRhiTexture* plane(std::size_t i) const { return bound[i] ? bound[i] : blackPlane.get(); }

    void bind()
    {
        const auto frag = QRhiShaderResourceBinding::FragmentStage;
        const auto both = QRhiShaderResourceBinding::VertexStage | frag;
        const bool made = bool(smallBindings);
        if (!made) smallBindings.reset(rhi->newShaderResourceBindings());
        smallBindings->setBindings({QRhiShaderResourceBinding::uniformBuffer(0, both, numbers.get()),
                                    QRhiShaderResourceBinding::sampledTexture(1, frag, plane(0), sampler.get()),
                                    QRhiShaderResourceBinding::sampledTexture(2, frag, plane(1), sampler.get()),
                                    QRhiShaderResourceBinding::sampledTexture(3, frag, plane(2), sampler.get())});
        if (made) smallBindings->updateResources();
        else smallBindings->create();
    }

    void bindSpread(std::size_t i, QRhiTexture* from)
    {
        const auto frag = QRhiShaderResourceBinding::FragmentStage;
        auto& b = spreadBindings[i];
        const bool made = bool(b);
        if (!made) b.reset(rhi->newShaderResourceBindings());
        b->setBindings({QRhiShaderResourceBinding::uniformBufferWithDynamicOffset(0, QRhiShaderResourceBinding::VertexStage | frag, spreadNumbers.get(), sizeof(SpreadNumbers)),
                        QRhiShaderResourceBinding::sampledTexture(1, frag, from, sampler.get())});
        if (made) b->updateResources();
        else b->create();
    }

    Owned<QRhiGraphicsPipeline> pipeline(const QString& name, QRhiShaderResourceBindings* bindings)
    {
        const QShader vertex = shader(u"picture.vert"_s), fragment = shader(name);
        if (!vertex.isValid() || !fragment.isValid()) return {};
        Owned<QRhiGraphicsPipeline> p(rhi->newGraphicsPipeline());
        p->setTopology(QRhiGraphicsPipeline::TriangleStrip);
        p->setShaderStages({{QRhiShaderStage::Vertex, vertex}, {QRhiShaderStage::Fragment, fragment}});
        QRhiVertexInputLayout layout;
        layout.setBindings({{4 * sizeof(float)}});
        layout.setAttributes({{0, 0, QRhiVertexInputAttribute::Float2, 0}, {0, 1, QRhiVertexInputAttribute::Float2, 2 * sizeof(float)}});
        p->setVertexInputLayout(layout);
        p->setShaderResourceBindings(bindings);
        p->setRenderPassDescriptor(pass.get());
        if (!p->create()) return {};
        return p;
    }

    bool hold(int which, QSize want)
    {
        auto& t = targets[std::size_t(which)];
        if (t.texture && t.texture->pixelSize() == want) return true;
        t = {};
        t.texture.reset(rhi->newTexture(QRhiTexture::RGB10A2, want, 1, QRhiTexture::RenderTarget));
        if (!t.texture->create()) return false;
        t.target.reset(rhi->newTextureRenderTarget({QRhiColorAttachment(t.texture.get())}));
        if (!pass) pass.reset(t.target->newCompatibleRenderPassDescriptor());
        t.target->setRenderPassDescriptor(pass.get());
        if (!t.target->create()) return false;
        t.shown = std::make_unique<Shown>(t.texture.get());
        return true;
    }

    bool prepare()
    {
        if (ready || !able) return ready;
        able = false; // until everything has worked
        sampler.reset(rhi->newSampler(QRhiSampler::Linear, QRhiSampler::Linear, QRhiSampler::None, QRhiSampler::ClampToEdge, QRhiSampler::ClampToEdge));
        square.reset(rhi->newBuffer(QRhiBuffer::Immutable, QRhiBuffer::VertexBuffer, 16 * sizeof(float)));
        numbers.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, NumbersMost));
        stride = quint32(rhi->ubufAligned(sizeof(SpreadNumbers)));
        spreadNumbers.reset(rhi->newBuffer(QRhiBuffer::Dynamic, QRhiBuffer::UniformBuffer, stride * quint32(Count)));
        if (!sampler->create() || !square->create() || !numbers->create() || !spreadNumbers->create()) return false;
        if (!hold(GlowOne, {1, 1})) return false;
        bind();
        bindSpread(0, black.get());
#ifdef Q_OS_WIN
        small = pipeline(u"picture-small-layer.frag"_s, smallBindings.get());
#else
        small = pipeline(u"picture-small.frag"_s, smallBindings.get());
#endif
        spread = pipeline(u"picture-spread.frag"_s, spreadBindings[0].get());
        able = ready = small && spread;
        if (!ready) qCWarning(smallLog, "no small pictures here");
        return ready;
    }
};

SmallPictures::SmallPictures(QQuickWindow* window) : d(std::make_unique<Parts>(window)) {}
SmallPictures::~SmallPictures() = default;
const std::array<QSGTexture*, 4>& SmallPictures::textures() const { return d->shown; }
bool SmallPictures::able() const { return d->able; }
bool SmallPictures::prepare() { return d->prepare(); }
QSGTexture* SmallPictures::nothing() const { return d->planeShown.get(); }

bool SmallPictures::make(int copies, const From& from)
{
    d->shown.fill(d->blackShown.get());
    if (!copies || !d->prepare() || from.bytes > NumbersMost) return false;
    auto* chain = d->window->swapChain();
    auto* commands = chain ? chain->currentFrameCommandBuffer() : nullptr;
    if (!commands) return false;

    const auto part = [&](int by) { return QSize(std::max(1, (from.size.width() + by - 1) / by), std::max(1, (from.size.height() + by - 1) / by)); };
    std::array<bool, Targets> wanted{true};
    for (std::size_t i = 0; i < Count; ++i) if (copies & SpreadFor[i]) wanted[std::size_t(Spreads[i].to)] = true;
    const bool resized = from.size != d->size;
    for (int i = 0; i < Targets; ++i) {
        if (!wanted[std::size_t(i)]) continue;
        const auto* before = d->targets[std::size_t(i)].texture.get();
        if (!d->hold(i, part(Part[i]))) return false;
        if (d->targets[std::size_t(i)].texture.get() == before && !resized) continue;
        for (std::size_t s = 0; s < Count; ++s) if (Spreads[s].from == i) d->bindSpread(s, d->targets[std::size_t(i)].texture.get());
    }
    d->size = from.size;
    std::array<QRhiTexture*, 3> planes{};
    for (std::size_t i = 0; i < 3; ++i) planes[i] = from.planes[i] ? from.planes[i]->rhiTexture() : nullptr;
    if (planes != d->bound) {
        d->bound = planes;
        d->bind();
    }

    auto* batch = d->rhi->nextResourceUpdateBatch();
    if (!d->filled) {
        static constexpr float corners[] = {-1, -1, 0, 0, 1, -1, 1, 0, -1, 1, 0, 1, 1, 1, 1, 1};
        batch->uploadStaticBuffer(d->square.get(), corners);
        d->filled = true;
    }
    // The first line of memory is the top of the picture, whichever end the card begins at.
    QMatrix4x4 way;
    if (d->rhi->isYUpInNDC() != d->rhi->isYUpInFramebuffer()) way.scale(1, -1);
    batch->updateDynamicBuffer(d->numbers.get(), 0, quint32(from.bytes), from.numbers);
    batch->updateDynamicBuffer(d->numbers.get(), 0, 64, way.constData());
    for (std::size_t i = 0; i < Count; ++i) {
        if (!(copies & SpreadFor[i])) continue;
        const auto& s = Spreads[i];
        const QSize read = part(Part[s.from]);
        const bool same = Part[s.from] == Part[s.to];
        SpreadNumbers n{};
        std::memcpy(n.matrix, way.constData(), 64);
        std::memcpy(n.toRgb, from.numbers + 64, 64);
        std::memcpy(n.level, from.level, 16);
        // Each read lies between four dots and takes them all in.
        const float reach[4] = {1.f / float(read.width()), 1.f / float(read.height()), same ? 0.5f : 1.f, same ? 2.5f : 3.f};
        std::memcpy(n.reach, reach, 16);
        n.kind[0] = s.kind;
        batch->updateDynamicBuffer(d->spreadNumbers.get(), quint32(i) * d->stride, sizeof(n), &n);
    }

    const auto draw = [&](int to, QRhiGraphicsPipeline* with, QRhiShaderResourceBindings* bindings, int slot) {
        const auto& t = d->targets[std::size_t(to)];
        commands->beginPass(t.target.get(), Qt::black, {1, 0}, std::exchange(batch, nullptr));
        commands->setGraphicsPipeline(with);
        const QSize size = t.texture->pixelSize();
        commands->setViewport({0, 0, float(size.width()), float(size.height())});
        const QRhiCommandBuffer::DynamicOffset offset{0, quint32(std::max(slot, 0)) * d->stride};
        commands->setShaderResources(bindings, slot < 0 ? 0 : 1, &offset);
        const QRhiCommandBuffer::VertexInput square(d->square.get(), 0);
        commands->setVertexInput(0, 1, &square);
        commands->draw(4);
        commands->endPass();
    };
    draw(Near, d->small.get(), d->smallBindings.get(), -1);
    for (std::size_t i = 0; i < Count; ++i) if (copies & SpreadFor[i]) draw(Spreads[i].to, d->spread.get(), d->spreadBindings[i].get(), int(i));

    const auto show = [&](std::size_t at, int which) { d->shown[at] = d->targets[std::size_t(which)].shown.get(); };
    if (copies & Soft) show(0, Around);
    if (copies & Glow) show(1, GlowOne);
    if (copies & Blur) show(2, Near), show(3, Far);
    return true;
}

} // namespace kumori
