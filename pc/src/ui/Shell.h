#pragma once

#include "app/AppModel.h"
#include "app/Discord.h"
#include "app/Player.h"
#include "app/Shortcuts.h"
#include "core/Filters.h"
#include "core/Settings.h"
#include "input/StreamInput.h"
#include "pads/Pads.h"
#include "ui/Awake.h"
#include "ui/HdrWindow.h"
#include "ui/Notice.h"
#include "ui/Spring.h"

#include <QElapsedTimer>
#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>

class QQmlEngine;
class QJSEngine;

namespace kumori {

// What the interface is built on: the app's parts under one name, how the player is steering it,
// and moving focus around the screen with arrows or a controller.
class Shell : public QObject {
    Q_OBJECT
    QML_NAMED_ELEMENT(App)
    QML_SINGLETON
    Q_PROPERTY(kumori::AppModel* model READ model CONSTANT)
    Q_PROPERTY(kumori::Settings* settings READ settings CONSTANT)
    Q_PROPERTY(kumori::Filters* filters READ filters CONSTANT)
    Q_PROPERTY(kumori::Player* player READ player CONSTANT)
    Q_PROPERTY(kumori::Pads* pads READ pads CONSTANT)
    Q_PROPERTY(kumori::Shortcuts* shortcuts READ shortcuts CONSTANT)
    // The mouse moved last, rather than a key or a controller.
    Q_PROPERTY(bool mouse READ mouse NOTIFY modeChanged)
    Q_PROPERTY(bool pad READ pad NOTIFY modeChanged)
    // The player moved the pointer themselves since the wheel last turned. What a scrolling page
    // carries under a resting pointer was not pointed at.
    Q_PROPERTY(bool pointing READ pointing NOTIFY pointingChanged)
    // The pointer is on its way across the window, too fast to mean anything it passes.
    Q_PROPERTY(bool rushing READ rushing NOTIFY rushingChanged)
    // The pointer moved a moment ago. What comes under it otherwise was carried there.
    Q_PROPERTY(bool moving READ moving NOTIFY movingChanged)
    // The window is on a television, or a session made for one, and is looked at from a couch.
    Q_PROPERTY(bool couch READ couch NOTIFY screenChanged)
    // Someone has touched something in the last minute and the window is in front. Backgrounds hold
    // still otherwise, so an idle Kumori costs nothing.
    Q_PROPERTY(bool awake READ awake NOTIFY awakeChanged)
    Q_PROPERTY(bool reduced READ reduced NOTIFY reducedChanged)
    // The graphics card can carry live glass and blur.
    Q_PROPERTY(bool rich READ rich NOTIFY richChanged)
    // Kumori can show HDR on this system, and the display the window is on shows it now.
    Q_PROPERTY(bool offersHdr READ offersHdr NOTIFY hdrChanged)
    Q_PROPERTY(bool showsHdr READ showsHdr NOTIFY hdrChanged)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString commit READ commit CONSTANT)
    Q_PROPERTY(QString system READ system CONSTANT)
    Q_PROPERTY(QString resolution READ resolution NOTIFY screenChanged)
    Q_PROPERTY(QString refresh READ refresh NOTIFY screenChanged)
    Q_PROPERTY(QString startPage READ startPage CONSTANT)
    Q_PROPERTY(QString windowed READ windowed CONSTANT)

public:
    static Shell* create(QQmlEngine*, QJSEngine*);
    static Shell* instance();

    AppModel* model() { return &m_model; }
    Settings* settings() { return &m_settings; }
    Filters* filters() { return &m_filters; }
    Player* player() { return &m_player; }
    Pads* pads() { return &m_pads; }
    Shortcuts* shortcuts() { return &m_shortcuts; }
    StreamInput* input() { return &m_input; }
    bool mouse() const { return m_mode == Mode::Mouse; }
    bool pad() const { return m_mode == Mode::Pad; }
    bool pointing() const { return m_pointing; }
    bool rushing() const { return m_rushing; }
    bool moving() const { return m_moving; }
    bool couch() const;
    bool awake() const { return m_awake; }
    bool reduced() const { return Frames::reduced; } // read many times in each frame
    bool rich() const { return m_rich; }
    bool offersHdr() const { return m_hdr && m_hdr->offered(); }
    bool showsHdr() const { return m_hdr && m_hdr->lit(); }
    QString version() const;
    QString commit() const;
    QString system() const;
    QString resolution() const;
    QString refresh() const;
    QString startPage() const { return m_startPage; }
    QString windowed() const { return m_windowed; }
    // Made-up games are on show, so a stream has only its game's art for a picture.
    Q_PROPERTY(bool demo MEMBER m_demo CONSTANT)
    void setDemo() { m_demo = true; }
    void setStartPage(const QString& p) { m_startPage = p; }
    // Without a graphics card the same screens have plain fades where others blur. Nothing else ever
    // takes the glass away: frames are late for many reasons, and the answer is to draw them faster.
    void setGraphics(bool software);
    // "1600x900", or empty to go by the settings.
    void setWindowed(const QString& size) { m_windowed = size; }

    void attach(QQuickWindow* window);

    // Moves focus from where it is to the nearest thing in that direction inside `scope`.
    Q_INVOKABLE void still(); // the pointer counts as moving again only once it does
    Q_INVOKABLE bool move(QQuickItem* scope, int key);
    // The first thing in `scope` that takes focus.
    Q_INVOKABLE bool enter(QQuickItem* scope);
    // Whether the pointer is inside `item` now, whatever may be lying over it.
    Q_INVOKABLE bool pointsAt(QQuickItem* item) const;
    Q_INVOKABLE void openLink(const QUrl& url);
    Q_INVOKABLE void copy(const QString& text);
    Q_INVOKABLE void watchScroll(bool on); // a page has set off, or has come to rest
    Q_INVOKABLE void lendClipboard(QObject* screen); // to what is shown on a WaylandCompositor
    Q_INVOKABLE QString icon(const QString& name) const;
    Q_INVOKABLE QString iconFont(const QString& name) const;
    // Where the stream's picture is in the window, and the size the rig draws at.
    Q_INVOKABLE void placePicture(QQuickItem* item, const QRectF& picture, const QSize& size);
    Q_INVOKABLE void typeText(const QString& text) { m_input.typeText(text); }
    Q_INVOKABLE void tapKey(int vk) { m_input.tapKey(vk); }
    // The window is asked to close. False while a session still has to be dealt with; the app ends
    // by itself once it has been.
    Q_INVOKABLE bool leaving();
    Q_INVOKABLE void stay() { nudge(); }
    Q_INVOKABLE bool atRest() const;
    // Works on what is being made in small pieces for so many ms, on top of a third of each frame.
    Q_INVOKABLE void make(int ms);

signals:
    void modeChanged();
    void pointingChanged();
    void rushingChanged();
    void movingChanged();
    void awakeChanged();
    void reducedChanged();
    void richChanged();
    void hdrChanged();
    void screenChanged();
    // The stream's shortcuts, by StreamAction, wherever the keys were pressed.
    void shortcut(int action);
    void scrolled(double dy);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    enum class Mode { Mouse, Keys, Pad };
    Shell();
    void setMode(Mode m);
    void setPointing(bool on);
    void setRushing(bool on);
    void track(QPointF at);
    void share();
    void tellDiscord();
    void nudge();
    void sleepIfIdle();
    void checkView();
    void catchUp();
    void watchReturn(qint64 away, bool hidden);
    bool watch(bool live);
    void report(const QString& what);
    void swapped();
    enum Part { Between, Sync, Draw, Swap };
    void reached(Part part);

    Settings m_settings;
    Filters m_filters{&m_settings};
    AppModel m_model;
    Pads m_pads;
    Player m_player;
    StreamInput m_input;
    Shortcuts m_shortcuts{&m_settings, &m_input};
    DiscordPresence m_discord{&m_settings};
    QPointer<QQuickWindow> m_window;
    QPointer<HdrWindow> m_hdr;
    Mode m_mode = Mode::Mouse;
    QPointF m_lastMouse;
    Awake m_screen;
    bool m_awake = true, m_rich = true, m_fromPad = false, m_demo = false, m_pointing = true;
    bool m_tabbing = false; // the Down or Up being sent is a Tab
    QTimer m_idle;
    // The pointer's speed in widths of the window a second, and the timers that notice it stop.
    double m_speed = 0;
    bool m_rushing = false, m_moving = false;
    QElapsedTimer m_moved;
    QTimer m_slowed, m_still;
    Notice m_notice;
    QString m_startPage, m_windowed;
    bool m_scrolls = false; // what is watched is a scroll
    // Coming back from another window or desktop.
    QElapsedTimer m_left;
    bool m_shown = false, m_hidden = false;
    int m_putOff = 0;
    QTimer m_catchUp;
    // How the frames after it come, for the log. The render thread counts them.
    struct Return {
        std::atomic<bool> on{false}, live{false}, moves{false};
        std::atomic<qint64> late{0}; // nanoseconds from which a frame counts as late
        std::mutex lock;             // the rest
        std::chrono::steady_clock::time_point last{}, at{};
        std::array<qint64, 4> parts{}, slowest{}; // of this frame, and of the late ones together
        bool moved = false;
        int frames = 0, missed = 0;
        std::chrono::steady_clock::time_point began{};
        std::array<qint64, 4> worstParts{};
        qint64 worst = 0, worstAt = 0; // the longest gap, and how long after the start it was over
        qint64 shown = 0, dropped = 0; // the stream's totals
    } m_return;
};

} // namespace kumori
