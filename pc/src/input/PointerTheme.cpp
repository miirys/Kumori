#include "input/WindowInput.h"

namespace kumori {

const char* const* themeNames(PointerShape shape)
{
    static constexpr const char* arrow[] = {"default", "left_ptr", nullptr};
    static constexpr const char* text[] = {"text", "xterm", nullptr};
    static constexpr const char* wait[] = {"wait", "watch", nullptr};
    static constexpr const char* cross[] = {"crosshair", "cross", nullptr};
    static constexpr const char* progress[] = {"progress", "left_ptr_watch", "half-busy", "watch", nullptr};
    static constexpr const char* nwse[] = {"nwse-resize", "size_fdiag", "bottom_right_corner", nullptr};
    static constexpr const char* nesw[] = {"nesw-resize", "size_bdiag", "bottom_left_corner", nullptr};
    static constexpr const char* ew[] = {"ew-resize", "size_hor", "sb_h_double_arrow", nullptr};
    static constexpr const char* ns[] = {"ns-resize", "size_ver", "sb_v_double_arrow", nullptr};
    static constexpr const char* move[] = {"move", "size_all", "fleur", nullptr};
    static constexpr const char* hand[] = {"pointer", "hand2", "pointing_hand", nullptr};
    static constexpr const char* help[] = {"help", "whats_this", "question_arrow", nullptr};
    switch (shape) {
    case PointerShape::Text: return text;
    case PointerShape::Wait: return wait;
    case PointerShape::Cross: return cross;
    case PointerShape::Progress: return progress;
    case PointerShape::ResizeNwse: return nwse;
    case PointerShape::ResizeNesw: return nesw;
    case PointerShape::ResizeEw: return ew;
    case PointerShape::ResizeNs: return ns;
    case PointerShape::Move: return move;
    case PointerShape::Hand: return hand;
    case PointerShape::Help: return help;
    case PointerShape::Hidden:
    case PointerShape::Arrow:
    case PointerShape::Unavailable: break;
    }
    return arrow;
}

} // namespace kumori
