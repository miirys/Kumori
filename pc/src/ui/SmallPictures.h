#pragma once

#include <QSGTexture>

#include <array>
#include <memory>

class QQuickWindow;

namespace kumori {

// Small copies of the stream's picture, for filters that need to know what lies around a dot. Each is
// made only while something asks for it, and only for a new picture. For the render thread.
class SmallPictures {
public:
    enum Copy {
        Soft = 1, // how a dot's brightness turns into its surroundings'
        Glow = 2, // the light around bright things
        Blur = 4, // the picture itself at a quarter of its size, and at an eighth, blurred
    };

    explicit SmallPictures(QQuickWindow* window);
    ~SmallPictures();

    // The planes to read, and the numbers as picture.glsl has them.
    struct From {
        std::array<QSGTexture*, 3> planes{};
        QSize size;
        const char* numbers = nullptr;
        int bytes = 0;
        const float* level = nullptr;
    };
    // Between two frames' drawings. `copies` are those wanted.
    bool make(int copies, const From& from);

    // In the order the shader has them. What was not made is black.
    const std::array<QSGTexture*, 4>& textures() const;

    // Whether this graphics card can.
    bool able() const;
    // Has the programs ready.
    bool prepare();
    // Something to draw from where there is no picture yet.
    QSGTexture* nothing() const;

private:
    struct Parts;
    std::unique_ptr<Parts> d;
};

} // namespace kumori
