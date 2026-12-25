#pragma once

#include <QSGTexture>
#include <QVector4D>

#include <array>
#include <memory>
#include <optional>

struct AVFrame;
class QQuickWindow;

namespace kumori {

// Gets decoded pictures into the textures the window draws from, with Direct3D 11. Where the card
// allows it that is the decoder's own texture. For the render thread.
class D3d11Planes {
public:
    struct Placed {
        std::array<QSGTexture*, 3> planes{};
        bool planar = false;
        double scale = 1; // makes up for how samples of more than 8 bits lie in their words
        QVector4D within{1, 1, 0, 0};
    };

    explicit D3d11Planes(QQuickWindow* window);
    ~D3d11Planes();

    // Empty when this card cannot show such a picture.
    std::optional<Placed> put(const AVFrame& frame);

private:
    struct Parts;
    std::unique_ptr<Parts> d;
};

} // namespace kumori
