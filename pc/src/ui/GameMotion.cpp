#include "ui/GameMotion.h"

#include <algorithm>
#include <cmath>

namespace kumori {

static double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
static double smooth(double t) { return t = clamp01(t), t * t * (3 - 2 * t); }

// A piece goes where the one ahead of it is. Turned round halfway, the order turns too, and the one now
// ahead may still be behind: then it waits for the picture to come by, or the rows would run into each
// other. So nothing ever goes out on the way home, or home on the way out.
static double homeward(double x, double ahead, double lead) { return std::min(std::max(x, 0.0), std::max(ahead, lead)); }
static double outward(double x, double ahead, double lead) { return std::max(std::min(x, 1.0), std::min(ahead, lead)); }

// The banner's picture is back in place a little before its words.
static constexpr double Settled = 0.08;
static constexpr double Quick = 0.09; // the one fade left with motion reduced

void Landing::begin(double x, double speed, double seconds)
{
    from = x, v = speed, length = seconds, t = 0;
    // Already on its way faster than this would take it: get there sooner rather than run past.
    if (v < 0) length = std::max(0.05, std::min(length, 4 * from / -v));
}

void Landing::step(SpringMath& s, double dt)
{
    t = std::min(length, t + dt);
    const double left = 1 - t / length, a = from, b = 3 * from + v * length, u = 1 - left;
    s.x = left * left * left * (a + b * u);
    s.v = left * left * (left * b - 3 * (a + b * u)) / length;
    if (over()) s.snap(0);
}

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

double GameMotion::grow() const
{
    return m_sinks ? clamp01(m_art.x) : m_art.x;
}
double GameMotion::sinkOpacity() const { return m_sinks ? smooth(grow() / Settled) : 1; }
double GameMotion::sinkZoom() const { return m_sinks ? smooth((grow() - Settled) / (1 - Settled)) : 0; }
double GameMotion::sinkCover() const { return m_sinks ? smooth(grow() / 0.4) : 1; }
// The tile's few lines and the page's are never both there to be read. Between them there is always its name.
double GameMotion::sinkWords() const { return m_sinks ? smooth((m_art.x - 0.4) / 0.45) : m_origin.isEmpty() || Frames::reduced ? 1 : smooth((m_art.x - 0.32) / 0.34); }
double GameMotion::tileWords() const { return m_sinks || m_origin.isEmpty() || Frames::reduced ? 0 : 1 - smooth(m_art.x / 0.3); }
double GameMotion::melted() const { return m_sinks || m_origin.isEmpty() || Frames::reduced ? 1 : clamp01((m_art.x - 0.02) / 0.36); }
double GameMotion::handover() const { return m_sinks || m_origin.isEmpty() || Frames::reduced ? 1 : clamp01((m_art.x - 0.02) / 0.3); }

// How much the picture hides the tile it grew from. At the tile it hides nothing, so the tile's
// own words come up through the picture as it lands.
double GameMotion::cover() const
{
    if (m_sinks || m_origin.isEmpty()) return 1;
    return smooth(grow() / 0.045);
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
    emit catchChanged();
    m_catch.set(0.4, 0.82);
    m_below.snap(0);
    m_below.set(Frames::reduced ? Quick : 0.6, 1);
    for (auto& f : m_follow) f.snap(0);
    m_mode = Mode::Open;
    if (Frames::reduced || origin.isEmpty()) {
        m_art.snap(1);
        for (auto& c : m_chain) c.snap(1);
        m_morph.snap(1);
        m_bud.snap(1);
        m_trail.snap(1);
        m_presence.set(Frames::reduced ? Quick : 0.46, 1);
        m_presence.snap(0);
        m_presence.target = 1;
    } else {
        m_art.snap(0);
        m_art.set(m_sinks ? 0.8 : 0.62, m_sinks ? 1 : 0.88);
        m_art.target = 1;
        for (auto& c : m_chain) c.snap(0);
        m_morph.snap(0);
        m_bud.snap(0);
        m_trail.snap(0);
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
    // A page that had hardly set off is back sooner.
    const double far = clamp01(m_art.x + 0.15 * std::max(0.0, m_art.v));
    m_landing.begin(m_art.x, m_art.v, m_sinks ? 0.34 + 0.16 * far : 0.32 + 0.15 * far);
    settleDown();
    emit stateChanged();
    go();
}

void GameMotion::fadeOut()
{
    m_mode = Mode::Fade;
    m_landing.begin(m_presence.x, m_presence.v, Frames::reduced ? 0.1 : 0.38);
    settleDown();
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

void GameMotion::settleDown()
{
    const bool calm = m_mode == Mode::Open && m_presence.x > 0.99 && std::abs(m_art.x - 1) < 0.004 && std::abs(m_art.v) < 0.06;
    if (calm == m_calm) return;
    m_calm = calm;
    emit calmChanged();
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
    // The card can still be settling after the page has given back the pointer.
    if (m_mode == Mode::Idle) {
        m_catch.step(dt);
        m_catch.settle();
        emit catchChanged();
        return m_catch.x != 0 || m_catch.v != 0;
    }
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
        for (int i = n - 1; i >= 0; --i) m_chain[std::size_t(i)].target = homeward(m_chain[std::size_t(i)].x, i == n - 1 ? lead : m_chain[std::size_t(i + 1)].x, lead);
    } else {
        for (int i = 0; i < n; ++i) m_chain[std::size_t(i)].target = outward(m_chain[std::size_t(i)].x, i == 0 ? lead : m_chain[std::size_t(i - 1)].x, lead);
    }
    // The buttons open as the picture grows: Play draws out, the round ones come out of its edge, the
    // last one behind the others. Leaving, the last one goes in first. On the banner another button is in
    // their place: they wait for it to go, and are gone before it is back.
    const double out = clamp01(leaving ? m_sinks ? (m_art.x - 0.6) / 0.32 : (lead - 0.42) / 0.5
                                       : m_sinks ? (m_art.x - 0.2) / 0.65 : (m_art.x - 0.12) / 0.85);
    const std::array<SpringMath*, 3> row = leaving ? std::array{&m_trail, &m_bud, &m_morph} : std::array{&m_morph, &m_bud, &m_trail};
    for (std::size_t i = 0; i < row.size(); ++i) {
        const double ahead = i ? row[i - 1]->x : out;
        if (leaving) row[i]->set(m_sinks ? 0.08 : 0.1, 1);
        else row[i]->set(i ? 0.32 : 0.36, i ? 0.54 : 0.6);
        row[i]->target = leaving ? homeward(row[i]->x, ahead, out) : outward(row[i]->x, ahead, out);
    }
    // The tile catches the picture as it comes home.
    if (m_mode == Mode::Close && !m_landed && !m_sinks && m_art.v < 0 && m_art.x < 0.015) {
        m_landed = true;
        m_catch.v -= 3.2;
    }

    bool moving = !m_waiting.empty();
    const auto step = [&](SpringMath& s) {
        s.step(dt);
        s.settle();
        moving |= s.x != s.target || s.v != 0;
    };
    if (m_mode == Mode::Close) m_landing.step(m_art, dt);
    else step(m_art);
    for (auto& c : m_chain) step(c);

    // A piece follows the last position of the one ahead. Give them the same time apart
    // on a slow screen as on a fast one.
    constexpr double tick = 1.0 / 240;
    for (double left = dt; left > 0; left -= tick) {
        if (m_scroll > m_follow[0].x + 0.01) m_scrollDown = true;
        else if (m_scroll < m_follow[n - 1].x - 0.01) m_scrollDown = false;
        if (m_scrollDown) {
            m_follow[0].target = m_scroll;
            for (int i = 1; i < n; ++i) m_follow[std::size_t(i)].target = m_follow[std::size_t(i - 1)].x;
        } else {
            m_follow[n - 1].target = m_scroll;
            for (int i = n - 2; i >= 0; --i) m_follow[std::size_t(i)].target = m_follow[std::size_t(i + 1)].x;
        }
        for (auto& f : m_follow) {
            f.step(std::min(left, tick));
            f.settle();
            moving |= f.x != f.target || f.v != 0;
        }
    }

    for (auto* s : {row[0], row[1], row[2], &m_below}) step(*s);
    if (m_mode == Mode::Fade) m_landing.step(m_presence, dt);
    else step(m_presence);
    if (m_catch.x != 0 || m_catch.v != 0) {
        step(m_catch);
        emit catchChanged();
    }
    for (auto& section : m_sections) for (auto& s : section) step(s);

    // Over once what is left is less than a pixel, not after the last breath of it.
    const double left = m_mode == Mode::Close ? std::abs(m_art.x) : m_presence.x;
    const bool done = leaving && (m_landing.over() || left < (m_mode == Mode::Fade ? 0.004 : m_sinks ? 0.0004 : 0.0002));
    if (done) {
        m_mode = Mode::Idle;
        m_artVisible = false;
        m_art.snap(0);
        for (auto& c : m_chain) c.snap(0);
        m_morph.snap(0);
        m_bud.snap(0);
        m_trail.snap(0);
        m_below.snap(0);
        m_presence.snap(1);
    }
    settleDown();
    const bool covers = m_mode == Mode::Open && m_art.x == 1 && m_presence.x == 1;
    if (covers != m_covers || done) {
        m_covers = covers;
        emit stateChanged();
    }
    measure();
    emit moved();
    if (done) {
        emit gone();
        return m_mode != Mode::Idle || m_catch.x != 0 || m_catch.v != 0;
    }
    return moving || leaving;
}

void GameMotion::measure()
{
    // Scrolled by hand the words trail the page less, and stay sharp.
    const double trail = m_direct ? 0.55 : 1, smear = m_direct ? 0 : 0.0003;
    for (std::size_t i = 0; i < PieceCount; ++i) {
        ChainLink& l = *m_links[i];
        if (Frames::reduced) {
            l.q = l.scaleX = l.scaleY = l.opacity = 1;
            l.dy = l.blur = 0;
        } else {
            // How far this piece trails the picture.
            const double lag = m_art.x - m_chain[i].x, stretch = std::clamp(lag * 0.18, -0.025, 0.035);
            l.q = m_chain[i].x;
            l.dy = lag * 70 + trail * (m_scroll - m_follow[i].x);
            l.scaleX = 1 - std::abs(stretch) * 0.25;
            l.scaleY = 1 + stretch;
            l.blur = std::min(3.0, std::abs(lag) * 7 + std::abs(m_follow[i].v) * smear);
            l.opacity = i == Lower ? clamp01((l.q - 0.3) / 0.5) : std::min(1.0, l.q * 2.2);
            // These were on the banner or the tile already. They set off from there whole, and barely trail, so
            // they land on it without a step.
            if (m_sinks ? i == Title || i == Genres || i == Buttons : !m_origin.isEmpty() && (i == Title || i == Genres)) {
                l.opacity = 1;
                l.dy = lag * 16 * smooth(grow() / 0.25) + trail * (m_scroll - m_follow[i].x);
                l.scaleX = l.scaleY = 1;
                l.blur = std::min(3.0, std::abs(m_follow[i].v) * smear);
            }
            // Between the banner's genres and its Play there is little room to hang low in.
            if (m_sinks && (i == Line1 || i == Line2)) l.dy = lag * 30 + trail * (m_scroll - m_follow[i].x);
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
