#include "ui/Spring.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace kumori {

void SpringMath::glide(double start, double tail)
{
    const double w = std::sqrt(start * tail);
    set(2 * std::numbers::pi / w, (start + tail) / (2 * w));
}

double SpringMath::fastest() const
{
    return 2 * std::numbers::pi / response * (damping + std::sqrt(std::max(0.0, damping * damping - 1)));
}

void SpringMath::step(double dt)
{
    if (x == target && v == 0) return;
    const double w = 2 * std::numbers::pi / response, decay = std::exp(-damping * w * dt), away = x - target;
    if (damping < 1) {
        const double wd = w * std::sqrt(1 - damping * damping), c = std::cos(wd * dt), s = std::sin(wd * dt);
        const double push = v + damping * w * away;
        x = target + decay * (away * c + push / wd * s);
        v = decay * (v * c - (w * w * away + damping * w * v) / wd * s);
    } else if (damping > 1) {
        const double quick = fastest(), slow = w * w / quick, a = (v + quick * away) / (quick - slow), b = away - a;
        const double es = a * std::exp(-slow * dt), eq = b * std::exp(-quick * dt);
        x = target + es + eq;
        v = -slow * es - quick * eq;
    } else {
        const double push = v + w * away;
        x = target + decay * (away + push * dt);
        v = decay * (v - w * push * dt);
    }
}

bool Frames::reduced = false;

Frames::Client::~Client() { Frames::shared().remove(this); }

Frames& Frames::shared()
{
    // Never taken down. Something can still be moving when the app ends, and by then the part of Qt
    // that a running animation signs off from is gone.
    static Frames& f = *new Frames;
    return f;
}

void Frames::add(Client* c)
{
    if (std::find(m_clients.begin(), m_clients.end(), c) == m_clients.end()) m_clients.push_back(c);
    if (state() != Running) {
        m_first = true;
        start();
    }
}

void Frames::remove(Client* c)
{
    // Left empty rather than taken out, because the list may be being walked.
    std::replace(m_clients.begin(), m_clients.end(), c, static_cast<Client*>(nullptr));
}

void Frames::setInView(bool inView)
{
    if (m_inView == inView) return;
    m_inView = inView;
    m_first = true;
    m_judged = m_late = m_strikes = 0;
    m_returned.start();
}

void Frames::updateCurrentTime(int)
{
    if (m_stepping || m_clients.empty()) return;
    double dt = m_period;
    if (m_first) m_clock.start();
    else {
        dt = double(m_clock.nsecsElapsed()) / 1e9;
        if (dt < m_period * 0.3) return;
        m_clock.start();
        // The compositor can stop asking for frames without a change of focus.
        if (dt > 0.1) {
            m_returned.start();
            m_judged = m_late = m_strikes = 0;
            dt = m_period;
        }
        // The desktop's own switching keeps the graphics card busy for a second or two.
        if (m_inView && m_returned.elapsed() >= 3000) judge(dt);
        // Timers wake a little early or late, but pictures are shown a whole number of refreshes
        // apart, so that is what everything moves by.
        const double whole = std::round(dt / m_period);
        if (whole >= 1 && std::abs(dt - whole * m_period) < m_period * 0.45) dt = whole * m_period;
        dt = std::min(dt, 1.0 / 20);
    }
    m_first = false;
    m_stepping = true;
    for (std::size_t i = 0; i < m_clients.size(); ++i) if (auto* c = m_clients[i]; c && !c->frame(dt) && m_clients[i] == c) m_clients[i] = nullptr;
    m_stepping = false;
    std::erase(m_clients, nullptr);
    if (m_clients.empty()) stop();
}

// One busy moment, such as pictures loading, says nothing about the graphics card. Several long
// stretches of movement in a row that each miss every fifth frame do.
void Frames::judge(double dt)
{
    if (!struggling) return;
    ++m_judged;
    if (dt > m_period * 1.6 && dt > 1.0 / 90) ++m_late;
    if (m_judged < 150) return;
    m_strikes = m_late * 5 > m_judged ? m_strikes + 1 : 0;
    m_judged = m_late = 0;
    if (m_strikes >= 4) std::exchange(struggling, nullptr)();
}

void Spring::setTo(double v)
{
    if (!m_started) {
        // The first value is where it begins, not somewhere to travel to.
        m_started = true;
        m_spring.snap(v);
        emit toChanged();
        emit valueChanged();
        return;
    }
    if (v == m_spring.target) return;
    m_tail = 0;
    aim(v);
}

void Spring::aim(double v)
{
    if (v == m_spring.target) return;
    m_spring.target = v;
    emit toChanged();
    go();
}

void Spring::snap(double v)
{
    m_started = true;
    const bool target = v != m_spring.target, value = v != m_spring.x;
    m_spring.snap(v);
    if (target) emit toChanged();
    if (value) emit valueChanged();
}

void Spring::push(double velocity)
{
    if (Frames::reduced) return;
    m_spring.v += velocity;
    go();
}

void Spring::shift(double by)
{
    if (by == 0) return;
    m_spring.x += by;
    emit valueChanged();
    go();
}

// The wheel only moves the target, never the speed, so notches flow into one another. What it adds
// to the speed comes within a few frames, and the rest takes its time. A wheel that keeps turning
// gets a longer tail than a single notch, which carries the speed over from one notch to the next. A
// fine wheel has no gaps to carry over and is followed closely.
static constexpr double glideStart = 32, glideOnce = 7, glideOn = 5, glideFine = 11, coastTail = 4.2;

void Spring::wheel(double notches, double step, double most, double grain)
{
    const double dt = m_wheeled.isValid() ? double(m_wheeled.nsecsElapsed()) / 1e9 : 1;
    m_wheeled.start();
    if (notches * m_turned < 0) m_turned = 0;
    m_turned = m_turned * std::exp(-dt / 0.12) + notches;
    // Turned quickly, each notch goes further, up to twice as far. This goes by how far the wheel was
    // turned and not by events, since fine wheels send many small ones.
    const double by = notches * step * (1 + std::clamp((std::abs(m_turned) - 1.5) / 4, 0.0, 1.0));
    // Travel already paid for is kept until the wheel turns the other way. A fine wheel springs back
    // a little when it is let go of, which is no turn.
    m_against = notches * (m_spring.target - m_spring.x) < 0 ? m_against + notches : 0;
    const bool turned = std::abs(m_against) >= 0.25;
    // Turned back, most of its speed goes at once, as if a hand were laid on it.
    if (turned && m_spring.v * notches < 0) m_spring.v *= 0.4;
    double to = std::clamp((turned ? m_spring.x : m_spring.target) + by, 0.0, most);
    if (grain > 0) to = std::min(std::round(to / grain), std::floor(most / grain + 1e-6)) * grain;
    if (Frames::reduced) return snap(to);
    aim(to);
    if (std::abs(notches) >= 0.5) m_tail = glideOnce + (glideOn - glideOnce) * std::clamp(std::abs(m_turned) - 1, 0.0, 1.0);
    else if (notches != 0 || m_tail == 0) m_tail = glideFine;
}

void Spring::follow(double v)
{
    const double dt = m_followed.isValid() ? double(m_followed.nsecsElapsed()) / 1e9 : 1;
    m_followed.start();
    const double keep = dt > 0.1 ? 0 : std::exp(-dt / 0.03);
    m_hand = dt > 0.1 ? 0 : m_hand * keep + (v - m_spring.x) / std::max(dt, 0.001) * (1 - keep);
    snap(v);
}

void Spring::release(double most, double grain)
{
    // A finger that stopped before it was lifted leaves it where it is.
    if (Frames::reduced || !m_followed.isValid() || m_followed.elapsed() > 60 || std::abs(m_hand) < 80) return;
    double to = std::clamp(m_spring.x + m_hand / coastTail, 0.0, most);
    if (grain > 0) to = std::min(std::round(to / grain), std::floor(most / grain)) * grain;
    m_spring.v = m_hand;
    m_hand = 0;
    aim(to);
    m_tail = coastTail;
}

void Spring::go()
{
    if (!m_moving) {
        m_moving = true;
        emit movingChanged();
    }
    Frames::shared().add(this);
}

bool Spring::frame(double dt)
{
    if (Frames::reduced) m_spring.set(0.09, 1);
    else if (m_tail > 0) m_spring.glide(glideStart, m_tail);
    else m_spring.set(m_response, m_damping);
    const double before = m_spring.x;
    if (m_bounded) {
        // A faster start would carry it past the new stop. Going the other way it is left to turn
        // round by itself, which takes a few frames.
        const double limit = (m_spring.target - before) * m_spring.fastest();
        if (m_spring.v * limit >= 0 && std::abs(m_spring.v) > std::abs(limit)) m_spring.v = limit;
    }
    m_spring.step(dt);
    if (m_bounded && std::abs(m_spring.x - m_spring.target) < m_near && std::abs(m_spring.v) < 20 * m_near) m_spring.snap(m_spring.target);
    else m_spring.settle(m_near);
    if (m_spring.x != before) emit valueChanged();
    const bool still = m_spring.x == m_spring.target && m_spring.v == 0;
    if (still && m_moving) {
        m_moving = false;
        emit movingChanged();
    }
    // A handler above may have sent it somewhere else already.
    return m_moving;
}

void Clock::start(double from)
{
    m_running = true;
    m_time = from;
    emit timeChanged();
    Frames::shared().add(this);
}

void Clock::reset()
{
    m_running = false;
    if (m_time == 0) return;
    m_time = 0;
    emit timeChanged();
}

bool Clock::frame(double dt)
{
    if (!m_running) return false;
    m_time = std::min(m_end, m_time + dt * m_rate);
    m_running = m_time < m_end;
    emit timeChanged();
    // A handler of either may have started it again.
    if (!m_running) emit done();
    return m_running;
}

} // namespace kumori
