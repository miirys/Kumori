#include "ui/GameMotion.h"

#include <algorithm>
#include <cmath>

namespace kumori {

static double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
static double smooth(double t) { return t = clamp01(t), t * t * (3 - 2 * t); }

// How small a page sinking back into the banner gets before it has gone, and where the banner's
// picture is back at rest. A spring without overshoot creeps through its last tenth, which would
// read as a wait at the end.
static constexpr double Sunk = 0.1, Settled = 0.12;
static constexpr double Quick = 0.09; // the one fade left with motion reduced

GameMotion::GameMotion(QObject* parent) : QObject(parent)
{
    for (auto& c : m_chain) c.set(0.075, 0.92);
    for (auto& c : m_follow) c.set(0.018, 0.98);
    for (auto& l : m_links) l = new ChainLink(this);
    m_presence.snap(1);
}

QVariantList GameMotion::links() const
{
    QVariantList out;
    for (auto* l : m_links) out.append(QVariant::fromValue(l));
    return out;
}

double GameMotion::grow() const { return m_sinks ? clamp01((m_art.x - Sunk) / (1 - Sunk)) : m_art.x; }
double GameMotion::sinkOpacity() const { return m_sinks ? smooth(grow() / Settled) : 1; }
double GameMotion::sinkZoom() const { return m_sinks ? smooth((grow() - Settled) / (1 - Settled)) : 0; }
double GameMotion::sinkCover() const { return m_sinks ? smooth((m_art.x - Sunk) / (0.4 - Sunk)) : 1; }
// Over a tile the page's words are gone before the tile's own come up, so a name is never read twice.
double GameMotion::sinkWords() const { return m_sinks ? smooth((m_art.x - 0.4) / 0.45) : m_origin.isEmpty() || Frames::reduced ? 1 : smooth((m_art.x - 0.1) / 0.3); }

// How much the picture hides the tile it grew from. At the tile it hides nothing, so the tile's
// own words come up through the picture as it lands.
double GameMotion::cover() const
{
    if (m_sinks || m_origin.isEmpty()) return 1;
    return smooth(std::max(m_art.x / 0.045, m_chain[Title].x / 0.3));
}

double GameMotion::reveal(int section, int item) const
{
    if (Frames::reduced || section < 0 || section >= int(m_sections.size()) || item + 1 >= int(m_sections[std::size_t(section)].size())) return 1;
    return m_sections[std::size_t(section)][std::size_t(item + 1)].x;
}

void GameMotion::go()
{
    if (m_covers) {
        m_covers = false;
        emit stateChanged();
    }
    Frames::shared().add(this);
}

void GameMotion::open(const QString& source, const QRectF& origin, const QList<int>& counts)
{
    m_source = source;
    m_origin = origin;
    m_sinks = source.startsWith(QLatin1String("hero|"));
    m_artVisible = true;
    m_landed = false;
    m_time = m_scroll = 0;
    m_scrollDown = true;
    m_waiting.clear();
    m_sections.clear();
    for (const int n : counts) {
        SpringMath s;
        s.set(0.5, 0.9);
        m_sections.emplace_back(std::size_t(n + 1), s);
    }
    m_catch.snap(0);
    m_catch.set(0.4, 0.82);
    m_below.snap(0);
    m_below.set(Frames::reduced ? Quick : 0.6, 1);
    for (auto& f : m_follow) f.snap(0);
    m_mode = Mode::Open;
    if (Frames::reduced || origin.isEmpty()) {
        m_art.snap(1);
        for (auto& c : m_chain) c.snap(1);
        m_morph.snap(1);
        m_presence.set(Frames::reduced ? Quick : 0.46, 1);
        m_presence.snap(0);
        m_presence.target = 1;
    } else {
        m_art.snap(0);
        m_art.set(m_sinks ? 0.8 : 0.62, m_sinks ? 1 : 0.88);
        m_art.target = 1;
        for (auto& c : m_chain) c.snap(0);
        m_morph.snap(0);
        m_presence.snap(1);
    }
    measure();
    emit stateChanged();
    emit moved();
    go();
}

void GameMotion::close()
{
    if (Frames::reduced || m_origin.isEmpty()) {
        fadeOut();
        return;
    }
    m_mode = Mode::Close;
    m_art.set(m_sinks ? 0.8 : 0.6, m_sinks ? 1 : 0.96);
    m_art.target = 0;
    emit stateChanged();
    go();
}

void GameMotion::fadeOut()
{
    m_mode = Mode::Fade;
    m_presence.set(Frames::reduced ? Quick : 0.46, 1);
    m_presence.target = 0;
    emit stateChanged();
    go();
}

void GameMotion::reopen()
{
    m_landed = false;
    m_mode = Mode::Open;
    m_artVisible = true;
    m_art.set(m_sinks ? 0.8 : 0.62, m_sinks ? 1 : 0.88);
    m_art.target = 1;
    m_presence.set(Frames::reduced ? Quick : 0.46, 1);
    m_presence.target = 1;
    emit stateChanged();
    go();
}

void GameMotion::setScroll(double y)
{
    if (std::abs(y - m_scroll) < 0.01) return;
    m_scroll = y;
    emit moved();
    Frames::shared().add(this);
}

// The sections fill in one step ahead of focus and tuck away again behind it on the way up.
void GameMotion::focusSection(int k)
{
    m_below.target = k >= 0 ? 1 : 0;
    for (int j = 0; j < int(m_sections.size()); ++j) {
        auto& springs = m_sections[std::size_t(j)];
        const bool on = k >= 0 && j <= k + 1;
        if ((springs[0].target == 1) == on) continue;
        springs[0].target = on ? 1 : 0;
        // Only the latest move counts: an item still waiting from the last one would undo this.
        std::erase_if(m_waiting, [j](const Waiting& w) { return w.section == j; });
        const int n = int(springs.size()) - 1;
        for (int i = 0; i < n; ++i) m_waiting.push_back({m_time + (on ? 0.05 + 0.055 * i : 0.035 * (n - 1 - i)), j, i + 1, on});
    }
    Frames::shared().add(this);
}

bool GameMotion::frame(double dt)
{
    m_time += dt;
    std::erase_if(m_waiting, [this](const Waiting& w) {
        if (w.at > m_time) return false;
        auto& s = m_sections[std::size_t(w.section)][std::size_t(w.item)];
        s.set(0.5 + 0.06 * (w.item - 1), 0.9);
        s.target = w.on ? 1 : 0;
        return true;
    });

    // Coming, the words follow the picture from the top down. Leaving, the lower part leads and
    // they follow it home in reverse.
    const bool leaving = m_mode == Mode::Close || m_mode == Mode::Fade;
    const double lead = m_mode == Mode::Fade ? m_presence.x : m_art.x;
    constexpr int n = PieceCount;
    if (leaving) {
        m_chain[n - 1].target = lead;
        for (int i = n - 2; i >= 0; --i) m_chain[std::size_t(i)].target = m_chain[std::size_t(i + 1)].x;
    } else {
        m_chain[0].target = lead;
        for (int i = 1; i < n; ++i) m_chain[std::size_t(i)].target = m_chain[std::size_t(i - 1)].x;
    }
    // Whichever way the page scrolls, the piece in front leads, so the block spreads and draws
    // back together instead of folding over itself.
    if (m_scroll > m_follow[0].x + 0.01) m_scrollDown = true;
    else if (m_scroll < m_follow[n - 1].x - 0.01) m_scrollDown = false;
    if (m_scrollDown) {
        m_follow[0].target = m_scroll;
        for (int i = 1; i < n; ++i) m_follow[std::size_t(i)].target = m_follow[std::size_t(i - 1)].x;
    } else {
        m_follow[n - 1].target = m_scroll;
        for (int i = n - 2; i >= 0; --i) m_follow[std::size_t(i)].target = m_follow[std::size_t(i + 1)].x;
    }
    m_morph.set(leaving ? 0.22 : 0.34, leaving ? 0.9 : 0.7);
    m_morph.target = clamp01((m_chain[Buttons].x - 0.6) / 0.4);
    // The tile catches the picture as it comes home.
    if (m_mode == Mode::Close && !m_landed && !m_sinks && m_art.x < 0.03) {
        m_landed = true;
        m_catch.v -= 3.2;
    }

    bool moving = !m_waiting.empty();
    const auto step = [&](SpringMath& s) {
        s.step(dt);
        s.settle();
        moving |= !s.resting(0) && (s.x != s.target || s.v != 0);
    };
    step(m_art);
    for (auto& c : m_chain) step(c);
    for (auto& f : m_follow) step(f);
    for (auto* s : {&m_morph, &m_below, &m_presence, &m_catch}) step(*s);
    for (auto& section : m_sections) for (auto& s : section) step(s);

    bool done = false;
    if (m_mode == Mode::Close) {
        done = m_sinks ? m_art.x < Sunk : std::all_of(m_chain.begin(), m_chain.end(), [](const SpringMath& c) { return c.x < 0.01; }) && m_art.x < 0.004 && std::abs(m_art.v) < 0.05;
    } else if (m_mode == Mode::Fade) {
        done = m_presence.x < 0.01;
    }
    if (done) {
        m_mode = Mode::Idle;
        m_artVisible = false;
        m_art.snap(0);
        for (auto& c : m_chain) c.snap(0);
        m_morph.snap(0);
        m_below.snap(0);
        m_presence.snap(1);
    }
    const bool covers = m_mode == Mode::Open && m_art.x == 1 && m_presence.x == 1;
    if (covers != m_covers || done) {
        m_covers = covers;
        emit stateChanged();
    }
    measure();
    emit moved();
    if (done) emit gone();
    return moving || (m_mode != Mode::Idle && leaving && !done);
}

void GameMotion::measure()
{
    for (std::size_t i = 0; i < PieceCount; ++i) {
        ChainLink& l = *m_links[i];
        if (Frames::reduced) {
            l.q = l.scaleX = l.scaleY = l.opacity = 1;
            l.dy = l.blur = 0;
        } else {
            // Measured from the leading spring itself, not from `grow`, which runs behind it on a
            // page from the banner.
            const double lag = m_art.x - m_chain[i].x, stretch = std::clamp(lag * 0.18, -0.025, 0.035);
            l.q = m_chain[i].x;
            l.dy = lag * 70 + (m_scroll - m_follow[i].x);
            l.scaleX = 1 - std::abs(stretch) * 0.25;
            l.scaleY = 1 + stretch;
            l.blur = std::min(3.0, std::abs(lag) * 7 + std::abs(m_follow[i].v) * 0.0003);
            l.opacity = i == Lower ? clamp01((l.q - 0.3) / 0.5) : std::min(1.0, l.q * 2.2);
            // These were on the banner already. They set off from there whole, and barely trail, so
            // they land on it without a step.
            if (m_sinks && (i == Title || i == Genres || i == Buttons)) {
                l.opacity = 1;
                l.dy = lag * 16 + (m_scroll - m_follow[i].x);
                l.scaleX = l.scaleY = 1;
                l.blur = std::min(3.0, std::abs(m_follow[i].v) * 0.0003);
            }
        }
        emit l.moved();
    }
}

void SectionReveal::setMotion(GameMotion* m)
{
    if (m == m_motion) return;
    if (m_motion) disconnect(m_motion, nullptr, this, nullptr);
    m_motion = m;
    if (m) connect(m, &GameMotion::moved, this, &SectionReveal::read);
    emit changed();
    read();
}

void SectionReveal::read()
{
    const double v = m_motion ? m_motion->reveal(m_section, m_item) : 1;
    if (v == m_value) return;
    m_value = v;
    emit valueChanged();
}

} // namespace kumori
