#pragma once

#include "ui/Spring.h"

#include <QRectF>
#include <QVariantList>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

namespace kumori {

class GameMotion;

// One piece of a game page's first screen, riding in the picture: it hangs a little below its
// place while it lags the piece ahead of it, stretches along the motion, and fades up.
class ChainLink : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    Q_PROPERTY(double q MEMBER q NOTIFY moved)
    Q_PROPERTY(double dy MEMBER dy NOTIFY moved)
    Q_PROPERTY(double scaleX MEMBER scaleX NOTIFY moved)
    Q_PROPERTY(double scaleY MEMBER scaleY NOTIFY moved)
    Q_PROPERTY(double blur MEMBER blur NOTIFY moved)
    Q_PROPERTY(double opacity MEMBER opacity NOTIFY moved)

public:
    using QObject::QObject;
    double q = 0, dy = 0, scaleX = 1, scaleY = 1, blur = 0, opacity = 0;

signals:
    void moved();
};

// The way back, from wherever and however fast something is moving now. A spring creeps up on its
// end, and cutting that short stops it dead. This sets off like one, but gets there at a set time
// with no speed left.
struct Landing {
    double from = 0, v = 0, length = 0, t = 0;

    void begin(double x, double speed, double seconds);
    void step(SpringMath& s, double dt);
    bool over() const { return t >= length; }
};

// Everything that moves when a game's page grows out of the tile that opened it. One spring leads,
// the picture's; every piece follows the one before it on springs of its own. Going back runs the
// same thing in reverse, and it can turn round at any point.
class GameMotion : public QObject, public Frames::Client {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(double grow READ grow NOTIFY moved)          // 0 at the tile, 1 filling the window
    Q_PROPERTY(double presence READ presence NOTIFY moved)
    // The row of buttons: Play, the ones that come out of it, and the last of those. They go a little
    // past their places and settle, and draw out along the way they go.
    Q_PROPERTY(double morph READ morph NOTIFY moved)
    Q_PROPERTY(double bud READ bud NOTIFY moved)
    Q_PROPERTY(double trail READ trail NOTIFY moved)
    Q_PROPERTY(double budPull READ budPull NOTIFY moved)
    Q_PROPERTY(double trailPull READ trailPull NOTIFY moved)
    // Over a tile its name and the line under it go all the way with the picture: `handover` is how far
    // they are the page's own by now. The rest of the tile's words goes first, and of the page's comes last.
    Q_PROPERTY(double handover READ handover NOTIFY moved)
    // How far a name that is drawn as a logo on the tile has become the page's written one.
    Q_PROPERTY(double melted READ melted NOTIFY moved)
    Q_PROPERTY(double tileWords READ tileWords NOTIFY moved)
    Q_PROPERTY(double glass READ glass NOTIFY moved)
    Q_PROPERTY(double below READ below NOTIFY moved)
    Q_PROPERTY(double cover READ cover NOTIFY moved)
    Q_PROPERTY(double tileCatch READ tileCatch NOTIFY catchChanged)
    Q_PROPERTY(double sinkZoom READ sinkZoom NOTIFY moved)
    Q_PROPERTY(double sinkCover READ sinkCover NOTIFY moved)
    Q_PROPERTY(double sinkOpacity READ sinkOpacity NOTIFY moved)
    Q_PROPERTY(double sinkWords READ sinkWords NOTIFY moved)
    Q_PROPERTY(bool hidesTile READ hidesTile NOTIFY moved)
    Q_PROPERTY(bool artVisible READ artVisible NOTIFY stateChanged)
    Q_PROPERTY(bool sinks READ sinks NOTIFY stateChanged)
    Q_PROPERTY(bool covers READ covers NOTIFY stateChanged) // at rest, hiding everything under it
    Q_PROPERTY(bool calm READ calm NOTIFY calmChanged)      // open, and so near rest that nobody sees a late frame
    Q_PROPERTY(bool leaving READ leaving NOTIFY stateChanged)
    Q_PROPERTY(QString source READ source NOTIFY stateChanged)
    Q_PROPERTY(QRectF origin READ origin NOTIFY stateChanged)
    Q_PROPERTY(double scroll READ scroll WRITE setScroll NOTIFY moved)
    Q_PROPERTY(bool direct MEMBER m_direct)
    Q_PROPERTY(QVariantList links READ links CONSTANT)

public:
    enum Piece { Hours, Publisher, Title, Genres, Line1, Line2, Buttons, Caption, Lower, PieceCount };
    Q_ENUM(Piece)

    explicit GameMotion(QObject* parent = nullptr);

    double grow() const;
    double presence() const { return m_presence.x; }
    double morph() const { return m_morph.x; }
    double bud() const { return m_bud.x; }
    double trail() const { return m_trail.x; }
    double budPull() const { return pull(m_bud); }
    double trailPull() const { return pull(m_trail); }
    double handover() const;
    double tileWords() const;
    double melted() const;
    double glass() const { return m_chain[Buttons].x; }
    double below() const { return m_below.x; }
    double cover() const;
    double tileCatch() const { return m_catch.x; }
    double sinkZoom() const;
    double sinkCover() const;
    double sinkOpacity() const;
    double sinkWords() const;
    bool hidesTile() const { return m_artVisible && cover() >= 1 && m_presence.x >= 1; }
    bool artVisible() const { return m_artVisible; }
    bool sinks() const { return m_sinks; }
    bool covers() const { return m_covers; }
    bool calm() const { return m_calm; }
    bool leaving() const { return m_mode == Mode::Close || m_mode == Mode::Fade; }
    QString source() const { return m_source; }
    QRectF origin() const { return m_origin; }
    double scroll() const { return m_scroll; }
    void setScroll(double y);
    QVariantList links() const;

    // `source` names the tile, or is empty for a page that comes up in place. One that starts with
    // "hero|" belongs to the banner, whose picture is already where the page draws it.
    Q_INVOKABLE void open(const QString& source, const QRectF& origin, const QList<int>& sections);
    Q_INVOKABLE void close();
    Q_INVOKABLE void fadeOut();
    Q_INVOKABLE void reopen();
    // Focus moved to a section of the page; -1 is the first screen.
    Q_INVOKABLE void focusSection(int k);

    bool frame(double dt) override;
    double reveal(int section, int item) const;

signals:
    void moved();
    void catchChanged();
    void stateChanged();
    void calmChanged();
    void gone();

private:
    enum class Mode { Idle, Open, Close, Fade };
    struct Waiting {
        double at;
        int section, item;
        bool on;
    };
    void go();
    void measure();
    void settleDown();
    static double pull(const SpringMath& s) { return std::min(0.1, 0.028 * std::abs(s.v)); }

    SpringMath m_art, m_morph, m_bud, m_trail, m_below, m_presence, m_catch;
    Landing m_landing;
    std::array<SpringMath, PieceCount> m_chain, m_follow; // following the picture, and the scroll
    std::array<ChainLink*, PieceCount> m_links;
    std::vector<std::vector<SpringMath>> m_sections;
    std::vector<Waiting> m_waiting;
    Mode m_mode = Mode::Idle;
    QString m_source;
    QRectF m_origin;
    double m_scroll = 0, m_time = 0;
    bool m_sinks = false, m_artVisible = false, m_covers = false, m_landed = false, m_calm = false, m_scrollDown = true, m_direct = false;
};

// How far one item of a lower section has come up: tucked at 0, in place at 1.
class SectionReveal : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(kumori::GameMotion* motion READ motion WRITE setMotion NOTIFY changed)
    Q_PROPERTY(int section MEMBER m_section NOTIFY changed)
    Q_PROPERTY(int item MEMBER m_item NOTIFY changed) // -1 for the heading
    Q_PROPERTY(double value READ value NOTIFY valueChanged)

public:
    using QObject::QObject;
    GameMotion* motion() const { return m_motion; }
    void setMotion(GameMotion* m);
    double value() const { return m_value; }

signals:
    void changed();
    void valueChanged();

private:
    void read();
    GameMotion* m_motion = nullptr;
    int m_section = 0, m_item = -1;
    double m_value = 0;
};

} // namespace kumori
