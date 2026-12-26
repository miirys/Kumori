#pragma once

#include "stream/Bytes.h"
#include "stream/InputLink.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <optional>
#include <string>

namespace kumori {

// Gets a native rig to say which pointer the game shows. A real one said "hidden" once as the
// stream began and then nothing more, with its own pointer still in the picture. NVIDIA's app is
// told of every change on the same rig. What makes the difference is not known, so the likely ways
// are tried one after another until the rig speaks, and the log says which one did it.
class PointerAsk {
public:
    using Clock = std::chrono::steady_clock;
    using Ms = std::chrono::milliseconds;

    enum Way {
        Again,      // ask for the pointer once more, now that there is a picture
        OffAndOn,   // stop asking, then ask
        Window,     // say again that the window is in front, and all that goes with it
        Outside,    // take the pointer out of the picture first, then ask
        Middle,     // put the pointer in the middle, as NVIDIA's app does, then ask
        Ways
    };
    static constexpr const char* name(Way w)
    {
        constexpr const char* names[] = {"asked again", "off and on", "window in front", "out of the picture first", "moved to the middle"};
        return w < Ways ? names[w] : "nothing";
    }

    struct Hands {
        std::function<void(Way)> take;          // carries one out
        std::function<void(bool)> drawInVideo;  // whether the rig paints its pointer
        std::function<void(const std::string&)> note;
    };

    explicit PointerAsk(Hands hands) : m_hands(std::move(hands)) {}

    // The first picture came. Before that a rig may have nothing to say about a pointer.
    void begin(Clock::time_point now)
    {
        if (m_state != State::Early) return;
        // One that has shown a pointer by itself needs none of this.
        m_state = m_visible ? State::Speaks : State::Trying;
        m_next = now + Ms(1500);
    }

    // The rig said something about its pointer.
    void told(InputLink::CursorSource source, View m, Clock::time_point now)
    {
        const bool answer = m_askedAt && now - *m_askedAt < Answer;
        if (answer) m_answers = true;
        // An image says nothing about being shown, but a rig that sends one is telling its changes.
        const bool shown = source == InputLink::CursorSource::SystemCommand ? m.size() >= 4 && (m[0] | m[1] | m[2] | m[3])
                         : source == InputLink::CursorSource::Channel       ? m.size() >= 2 && (m[0] | m[1])
                                                                            : true;
        if (shown && !m_visible) m_shownAt = now, m_repeats = 0;
        m_visible = shown;
        if (m_state == State::Trying) {
            if (answer && m_said++ < 20) m_hands.note(std::string("the rig answered \"") + name(m_way) + "\": " + (shown ? "a pointer" : "hidden"));
            if (!shown) return;
            m_hands.note(std::string("the rig shows a pointer, after \"") + name(m_way) + "\", round " + std::to_string(m_round + 1));
            m_state = answer ? State::Polling : State::Speaks;
            m_next = now + Poll;
        } else if (m_state == State::Polling && !answer) {
            m_hands.note("the rig tells of its pointer by itself");
            m_state = State::Speaks;
        }
    }

    void tick(Clock::time_point now)
    {
        // A rig that did not take the pointer out of the picture the first time is told again.
        if (m_visible && m_shownAt && m_repeats < 2 && now - *m_shownAt > Ms(m_repeats ? 3000 : 1000)) {
            ++m_repeats;
            if (!m_inVideo) m_hands.drawInVideo(false);
        }
        if (now < m_next) return;
        if (m_state == State::Trying) {
            m_way = Way(m_step++);
            if (m_way == Middle && m_round) m_way = Ways; // once is enough, it could turn the view in a game
            if (m_way == Ways) {
                m_hands.drawInVideo(true);
                m_step = 0;
                m_next = now + Ms(12000);
                m_way = Again;
                if (++m_round == Rounds) {
                    m_hands.note(m_answers ? "the rig only says \"hidden\", and is asked every second from here on" : "the rig says nothing about its pointer, so it stays in the picture");
                    m_state = m_answers ? State::Polling : State::Silent;
                }
                return;
            }
            m_hands.note(std::string("trying \"") + name(m_way) + '"');
            ask(m_way, now);
            m_next = now + Ms(3000);
        } else if (m_state == State::Polling) {
            // Its state comes only with an answer, so it is asked for as long as the game runs.
            ask(m_way == OffAndOn ? OffAndOn : Again, now);
            m_next = now + Poll;
        }
    }

    // What the rig was told last, by whoever told it.
    void setInVideo(bool on) { m_inVideo = on; }

private:
    static constexpr Ms Answer{400}, Poll{1000};
    static constexpr int Rounds = 3;
    enum class State { Early, Trying, Polling, Speaks, Silent };

    void ask(Way way, Clock::time_point now)
    {
        m_askedAt = now;
        m_hands.take(way);
    }

    Hands m_hands;
    State m_state = State::Early;
    Way m_way = Again;
    int m_step = 0, m_round = 0, m_said = 0, m_repeats = 0;
    bool m_visible = false, m_answers = false;
    std::atomic<bool> m_inVideo{true};
    Clock::time_point m_next{};
    std::optional<Clock::time_point> m_askedAt, m_shownAt;
};

} // namespace kumori
