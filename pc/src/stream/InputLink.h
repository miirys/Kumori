#pragma once

#include <cstdint>
#include <functional>
#include <span>

namespace kumori {

// The way into the rig for anything a player does. Each transport implements it. Every call is
// safe from any thread, and `send` never waits: it either queues the bytes on the transport's own
// thread or reports that the lane is not open.
class InputLink {
public:
    enum class Route {
        WebRtc, // data channels `input_channel_v1` and `input_channel_partially_reliable`
        Nvst,   // control commands on the native bundle
    };

    enum class Lane {
        Ordered,   // arrives, and in order: keys, buttons, wheel, a pad that joins or leaves
        Unordered, // newest wins: pointer motion, pad state
    };

    // Where a cursor message came from. The layouts differ, so the reader needs to know.
    enum class CursorSource {
        Channel,       // WebRTC `cursor_channel`, one whole message
        SystemCommand, // NVST 0x010f, the payload only
        BitmapCommand, // NVST 0x0110, the payload only
    };

    using CursorHandler = std::function<void(CursorSource, std::span<const std::uint8_t>)>;

    virtual ~InputLink() = default;

    virtual Route route() const = 0;

    // The input protocol the rig announced, or 0 while it has not said hello. Nothing sent before
    // the hello is read by the rig.
    virtual int protocolVersion() const = 0;

    // Microseconds on the clock the rig expects in input timestamps for this route.
    virtual std::uint64_t clockMicros() const = 0;

    // WebRTC: one data channel message, already framed for `protocolVersion`.
    virtual bool send(Lane lane, std::span<const std::uint8_t> message) = 0;

    // NVST: one control command, without its code and length header.
    virtual bool sendCommand(Lane lane, std::uint16_t code, std::span<const std::uint8_t> payload) = 0;

    // Called on the transport's thread. Hand the work on; do not block.
    // Setting an empty handler returns once no call is running.
    virtual void onCursor(CursorHandler handler) = 0;
};

} // namespace kumori
