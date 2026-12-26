#include "ui/Spring.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace kumori {

void SpringMath::step(double dt)
{
    if (x == target && v == 0) return;
    const double w = 2 * std::numbers::pi / response, decay = std::exp(-damping * w * dt), away = x - target;
    if (damping < 1) {
        const double wd = w * std::sqrt(1 - damping * damping), c = std::cos(wd * dt), s = std::sin(wd * dt);
        const double push = v + damping * w * away;
        x = target + decay * (away * c + push / wd * s);
        v = decay * (v * c - (w * w * away + damping * w * v) / wd * s);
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

void Frames::updateCurrentTime(int)
{
    if (m_stepping || m_clients.empty()) return;
    double dt = m_period;
    if (m_first) m_clock.start();
    else {
        dt = double(m_clock.nsecsElapsed()) / 1e9;
        if (dt < m_period * 0.3) return;
        m_clock.start();
        judge(dt);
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
    else m_spring.set(m_response, m_damping);
    const double before = m_spring.x;
    m_spring.step(dt);
    m_spring.settle(m_near);
    if (m_spring.x != before) emit valueChanged();
    const bool still = m_spring.x == m_spring.target && m_spring.v == 0;
    if (still && m_moving) {
        m_moving = false;
        emit movingChanged();
    }
    // A handler above may have sent it somewhere else already.
    return m_moving;
}

} // namespace kumori
