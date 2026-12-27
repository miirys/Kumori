#pragma once

#include <QSize>
#include <QString>

#include <array>
#include <functional>
#include <vector>

struct ID3D11Device;

namespace kumori {

enum class Codec { H264, Hevc, Av1 };
constexpr std::array AllCodecs{Codec::Av1, Codec::Hevc, Codec::H264};
QString codecName(Codec c); // "H264", "HEVC", "AV1"

// The ways this computer can decode video.
enum class Decode {
    Vaapi,    // Intel and AMD graphics, and others with a VA-API driver
    Cuda,     // NVIDIA's own driver
    V4l2,     // small ARM boards
    D3d11,    // Windows
    Software,
};
QString decodeName(Decode d);

// What the window is drawn with. Filled in once by the render thread when the window first comes
// up, because only it knows which graphics card the desktop picked.
struct Graphics {
    QString name;             // as the driver puts it
    QString renderNode;       // "/dev/dri/renderD128"; empty when the driver does not say
    bool nvidia = false;      // NVIDIA's own driver
    bool dmabuf = false;      // decoded pictures can be drawn where they lie
    bool modifiers = false;   // and may be tiled
    bool software = false;    // no graphics card at all
};

// Looks once at what the machine can do and picks the fastest way through it for each codec. It is
// all worked out behind the scenes; nothing here is ever shown.
namespace hardware {

// Called on the render thread when the window has its graphics context.
void describe(const Graphics& g);
#ifdef Q_OS_WIN
// The device the window is drawn with. Pictures are decoded on it as well, so that they never leave
// the graphics card. It changes when the driver is updated or restarts; null when it goes away.
void setDevice(ID3D11Device* device);
// A reference the caller gives back with Release, or null.
ID3D11Device* device();
#endif
// Starts looking on a thread of its own.
void look();
// The answers wait for the look to finish, which takes some tens of milliseconds at start.
const Graphics& graphics();

struct Way {
    Decode decode;
    QString device;    // the card, where there is a choice
    QSize largest;     // zero when the driver does not say
    bool slow = false; // done by the card's shaders rather than by a video chip
    bool deep = false; // ten bits as well
};
// Best first, always ending in software.
std::vector<Way> ways(Codec c);
bool decodesInHardware(Codec c, QSize size = {});
// Whether the way that would be used can do ten bits.
bool decodesDeep(Codec c, QSize size);
// The codec to ask for when the player left it to Kumori.
std::vector<Codec> preferred(QSize size, int fps);

} // namespace hardware
} // namespace kumori
