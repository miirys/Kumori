#pragma once

#include <QImage>
#include <QPoint>
#include <QPointF>

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <utility>

namespace kumori {

// Windows' standard pointers, in the order the rig numbers them.
enum class PointerShape : std::uint8_t {
    Hidden,
    Arrow,
    Text,
    Wait,
    Cross,
    Progress,
    ResizeNwse,
    ResizeNesw,
    ResizeEw,
    ResizeNs,
    Move,
    Unavailable, // GeForce NOW shows a plain arrow for this one
    Hand,
    Help,
};
inline constexpr std::uint32_t kPointerShapeCount = 14;

// A pointer the game drew itself.
struct PointerImage {
    QImage pixels;
    QPoint hotspot;
    double scale = 1; // display scale of the rig's desktop the image was made for
    bool blank = false; // nothing in it can be seen
};

// One cursor message from the rig.
struct CursorMessage {
    bool custom = false;
    std::uint32_t id = 0;
    // Custom pointers carry their image once. Later messages only name the id.
    std::optional<PointerImage> image;
    // Where the rig's pointer is, as fractions of 65535 of the picture.
    std::optional<std::pair<std::uint16_t, std::uint16_t>> position;
    // False when the message only brings a shape and must not end mouse-look.
    bool endsMouseLook = true;
};

// WebRTC `cursor_channel`. Known in full from GeForce NOW's web client.
std::optional<CursorMessage> readChannelCursor(std::span<const std::uint8_t> message);

// NVST command 0x010f: one of the standard pointers.
std::optional<CursorMessage> readSystemCursor(std::span<const std::uint8_t> payload);

// NVST command 0x0110: the game's own pointer. Its layout is not documented anywhere, so this
// accepts a payload only when one known way of writing such a message explains every byte of it.
// Anything else is empty, and the rig is left to draw that pointer into the video.
std::optional<CursorMessage> readBitmapCursor(std::span<const std::uint8_t> payload);

// What the pointer should be right now, after the messages so far.
class CursorModel {
public:
    // A pointer that cannot be shown, for whatever reason, becomes the arrow. Keeping the one
    // before it would leave the wrong pointer up until the next change.
    void apply(const CursorMessage& message);
    void reset() { *this = {}; }

    // The game hid its pointer and wants raw movement.
    bool relative() const { return !m_image && m_shape == PointerShape::Hidden; }
    // There is a pointer to be seen.
    bool visible() const { return !relative() && !(m_image && m_image->blank); }
    PointerShape shape() const { return m_shape; }
    // The game's own pointer, or null when `shape` says it all.
    const PointerImage* image() const { return m_image; }

    // Where the pointer reappears, as fractions of the picture. Only set by the message that ends
    // mouse-look: the player moves it from there on.
    std::optional<QPointF> takeReappearance() { return std::exchange(m_reappearance, std::nullopt); }

private:
    std::map<std::uint32_t, PointerImage> m_images;
    const PointerImage* m_image = nullptr;
    PointerShape m_shape = PointerShape::Arrow;
    std::optional<QPointF> m_reappearance;

public:
    CursorModel() = default;
    CursorModel(const CursorModel&) = delete;
    CursorModel& operator=(const CursorModel&) = delete;
    CursorModel(CursorModel&&) = default;
    CursorModel& operator=(CursorModel&&) = default;
};

// The image as it should reach the screen, in physical pixels. GeForce NOW enlarges pointers only
// by whole numbers, so they stay sharp, and never by the size of the window.
PointerImage fitToScreen(const PointerImage& image, double devicePixelRatio);

} // namespace kumori
