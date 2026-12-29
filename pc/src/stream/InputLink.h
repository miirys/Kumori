#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <span>
#include <utility>
#include <vector>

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
        Unordered, // each counts, whenever it comes: movement, pad state
        Newest,    // a lost one is not worth sending again, because the next says more: places
        Steps,     // as `Unordered`, but none overtakes another: a pad's buttons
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

    // Whether the rig has named a pointer to show on this connection. "Hidden" does not count.
    virtual bool pointerSeen() const { return false; }

    static bool showsPointer(CursorSource source, std::span<const std::uint8_t> m)
    {
        switch (source) {
        case CursorSource::Channel: return m.size() >= 2 && (m[0] | m[1]);
        case CursorSource::SystemCommand: return m.size() >= 4 && (m[0] | m[1] | m[2] | m[3]);
        case CursorSource::BitmapCommand: break; // a rig that sends images is telling its changes
        }
        return true;
    }
};

// Passes cursor messages on. The rig sends each pointer image once, and the first ones come before
// the picture does, so what nobody has asked for yet is kept for the first one who asks.
class CursorInbox {
public:
    void listen(InputLink::CursorHandler handler)
    {
        const std::scoped_lock hold(m_lock);
        m_handler = std::move(handler);
        if (!m_handler) return;
        m_heard = true;
        for (const auto& [source, message] : std::exchange(m_early, {})) m_handler(source, message);
    }
    void take(InputLink::CursorSource source, std::span<const std::uint8_t> message)
    {
        if (InputLink::showsPointer(source, message)) m_seen = true;
        const std::scoped_lock hold(m_lock);
        if (m_handler) m_handler(source, message);
        else if (!m_heard && m_early.size() < kMostEarly) m_early.emplace_back(source, std::vector(message.begin(), message.end()));
    }

    bool seen() const { return m_seen; }

private:
    static constexpr std::size_t kMostEarly = 512;
    std::mutex m_lock;
    InputLink::CursorHandler m_handler;
    std::vector<std::pair<InputLink::CursorSource, std::vector<std::uint8_t>>> m_early;
    bool m_heard = false;
    std::atomic<bool> m_seen{false};
};

} // namespace kumori
