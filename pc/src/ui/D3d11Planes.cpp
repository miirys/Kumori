#include "ui/D3d11Planes.h"

#ifdef Q_OS_WIN

#include <QLoggingCategory>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <rhi/qrhi.h>

#include <d3d11.h>
#include <wrl/client.h>

#include <map>

extern "C" {
#include <libavutil/frame.h>
#include <libavutil/hwcontext.h>
}

namespace kumori {

using Microsoft::WRL::ComPtr;

Q_LOGGING_CATEGORY(planesLog, "kumori.picture.d3d11")

namespace {

// Hands Qt one plane of a texture that is not its own.
class Plane final : public QSGTexture {
public:
    Plane()
    {
        setFiltering(Linear);
        setHorizontalWrapMode(ClampToEdge);
        setVerticalWrapMode(ClampToEdge);
    }
    qint64 comparisonKey() const override { return qint64(m_texture); }
    QRhiTexture* rhiTexture() const override { return m_texture; }
    QSize textureSize() const override { return m_texture ? m_texture->pixelSize() : QSize(); }
    bool hasAlphaChannel() const override { return false; }
    bool hasMipmaps() const override { return false; }
    void show(QRhiTexture* t) { m_texture = t; }

private:
    QRhiTexture* m_texture = nullptr;
};

// Qt may still be drawing with one that is no longer wanted.
struct Later {
    void operator()(QRhiTexture* t) const { t->deleteLater(); }
};
using View = std::unique_ptr<QRhiTexture, Later>;

struct Storage {
    ComPtr<ID3D11Texture2D> texture;
    QSize size;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    std::array<View, 2> views;
};

} // namespace

struct D3d11Planes::Parts {
    QRhi* rhi = nullptr;
    ID3D11Device* device = nullptr; // the window's, which outlives everything drawn in it
    ID3D11DeviceContext* context = nullptr;
    std::array<Plane, 3> planes;
    std::array<Storage, 3> kept;

    // Views of the decoder's texture, by layer.
    ComPtr<ID3D11Texture2D> decoder;
    std::map<UINT, std::array<View, 2>> layers;

    View view(ID3D11Texture2D* texture, QRhiTexture::Format format, QSize size, UINT layer, UINT layers_) const
    {
        View v(rhi->newTextureArray(format, int(layers_), size));
        v->setArrayRange(int(layer), 1);
        if (!v->createFrom({quint64(texture), 0})) return {};
        return v;
    }

    std::array<View, 2> viewsOf(ID3D11Texture2D* texture, const D3D11_TEXTURE2D_DESC& about, UINT layer) const
    {
        const bool deep = about.Format == DXGI_FORMAT_P010;
        const QSize size(int(about.Width), int(about.Height));
        std::array<View, 2> out{view(texture, deep ? QRhiTexture::R16 : QRhiTexture::R8, size, layer, about.ArraySize),
                                view(texture, deep ? QRhiTexture::RG16 : QRhiTexture::RG8, size / 2, layer, about.ArraySize)};
        if (!out[0] || !out[1]) return {};
        return out;
    }

    // Storage of our own, made only when something about it changes.
    bool hold(std::size_t at, QSize size, DXGI_FORMAT format)
    {
        auto& k = kept[at];
        if (k.texture && k.size == size && k.format == format) return true;
        k = {};
        D3D11_TEXTURE2D_DESC want{};
        want.Width = UINT(size.width());
        want.Height = UINT(size.height());
        want.MipLevels = want.ArraySize = 1;
        want.Format = format;
        want.SampleDesc.Count = 1;
        want.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        if (FAILED(device->CreateTexture2D(&want, nullptr, &k.texture))) return false;
        if (format == DXGI_FORMAT_NV12 || format == DXGI_FORMAT_P010) {
            k.views = viewsOf(k.texture.Get(), want, 0);
        } else {
            const auto f = format == DXGI_FORMAT_R8_UNORM ? QRhiTexture::R8 : format == DXGI_FORMAT_R8G8_UNORM ? QRhiTexture::RG8 : format == DXGI_FORMAT_R16_UNORM ? QRhiTexture::R16 : QRhiTexture::RG16;
            k.views[0] = view(k.texture.Get(), f, size, 0, 1);
        }
        if (!k.views[0]) {
            k = {};
            return false;
        }
        k.size = size;
        k.format = format;
        return true;
    }

    std::optional<Placed> upload(const AVFrame& f, std::size_t count, bool deep)
    {
        for (std::size_t i = 0; i < count; ++i) {
            const QSize size = i ? QSize((f.width + 1) / 2, (f.height + 1) / 2) : QSize(f.width, f.height);
            const bool pair = count == 2 && i;
            if (!hold(i, size, deep ? (pair ? DXGI_FORMAT_R16G16_UNORM : DXGI_FORMAT_R16_UNORM) : (pair ? DXGI_FORMAT_R8G8_UNORM : DXGI_FORMAT_R8_UNORM))) return {};
            context->UpdateSubresource(kept[i].texture.Get(), 0, nullptr, f.data[i], UINT(f.linesize[i]), 0);
            planes[i].show(kept[i].views[0].get());
        }
        Placed p;
        p.planar = count == 3;
        p.within = {1, 1, 1.f / float(f.width), 1.f / float(f.height)};
        return p;
    }

    std::optional<Placed> decoded(const AVFrame& f)
    {
        auto* texture = reinterpret_cast<ID3D11Texture2D*>(f.data[0]);
        const UINT layer = UINT(reinterpret_cast<std::intptr_t>(f.data[1]));
        ComPtr<ID3D11Device> home;
        texture->GetDevice(&home);
        if (home.Get() != device) return {}; // from before the driver restarted
        D3D11_TEXTURE2D_DESC about;
        texture->GetDesc(&about);
        if (about.Format != DXGI_FORMAT_NV12 && about.Format != DXGI_FORMAT_P010) return {};
        Placed p;
        if (about.Format == DXGI_FORMAT_P010) p.scale = 65535.0 / 65472.0;
        if (about.BindFlags & D3D11_BIND_SHADER_RESOURCE) {
            if (decoder.Get() != texture) {
                layers.clear();
                decoder = texture;
            }
            auto& views = layers[layer];
            if (!views[0]) views = viewsOf(texture, about, layer);
            if (!views[0]) return {};
            planes[0].show(views[0].get());
            planes[1].show(views[1].get());
            p.within = {float(f.width) / float(about.Width), float(f.height) / float(about.Height), 1.f / float(about.Width), 1.f / float(about.Height)};
            return p;
        }
        // These formats only come in even sizes.
        const QSize size((f.width + 1) / 2 * 2, (f.height + 1) / 2 * 2);
        if (!hold(0, size, about.Format)) return {};
        const D3D11_BOX part{0, 0, 0, UINT(size.width()), UINT(size.height()), 1};
        context->CopySubresourceRegion(kept[0].texture.Get(), 0, 0, 0, 0, texture, layer, &part);
        planes[0].show(kept[0].views[0].get());
        planes[1].show(kept[0].views[1].get());
        p.within = {float(f.width) / float(size.width()), float(f.height) / float(size.height()), 1.f / float(size.width()), 1.f / float(size.height())};
        return p;
    }
};

D3d11Planes::D3d11Planes(QQuickWindow* window) : d(std::make_unique<Parts>())
{
    const auto* r = window->rendererInterface();
    d->rhi = window->rhi();
    d->device = static_cast<ID3D11Device*>(r->getResource(window, QSGRendererInterface::DeviceResource));
    d->context = static_cast<ID3D11DeviceContext*>(r->getResource(window, QSGRendererInterface::DeviceContextResource));
}

D3d11Planes::~D3d11Planes() = default;

std::optional<D3d11Planes::Placed> D3d11Planes::put(const AVFrame& f)
{
    if (!d->rhi || !d->device || !d->context) return {};
    std::optional<Placed> p;
    switch (f.format) {
    case AV_PIX_FMT_D3D11: p = d->decoded(f); break;
    case AV_PIX_FMT_NV12: p = d->upload(f, 2, false); break;
    case AV_PIX_FMT_YUV420P:
    case AV_PIX_FMT_YUVJ420P: p = d->upload(f, 3, false); break;
    case AV_PIX_FMT_P010:
        if ((p = d->upload(f, 2, true))) p->scale = 65535.0 / 65472.0;
        break;
    case AV_PIX_FMT_YUV420P10:
        if ((p = d->upload(f, 3, true))) p->scale = 65535.0 / 1023.0;
        break;
    default: qCWarning(planesLog) << "cannot draw format" << f.format;
    }
    if (p) p->planes = {&d->planes[0], &d->planes[1], &d->planes[p->planar ? 2 : 1]};
    return p;
}

} // namespace kumori

#endif
