// The lists of choices, pressed while they are still coming out. The whole interface runs on made-up
// games, in a window that nothing is drawn for, by the real clock.
#include "ui/Images.h"
#include "ui/Shell.h"

#include <QDir>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickItem>
#include <QQuickWindow>
#include <QSGRendererInterface>
#include <QTemporaryDir>
#include <QTest>

using namespace Qt::StringLiterals;
using namespace kumori;

namespace {

QQuickWindow* window = nullptr;
Shell* shell = nullptr;

template<typename Fits>
void gather(QQuickItem* in, const Fits& fits, QList<QQuickItem*>& out)
{
    if (!in->isVisible()) return;
    if (fits(in)) out.append(in);
    for (QQuickItem* c : in->childItems()) gather(c, fits, out);
}
template<typename Fits>
QList<QQuickItem*> all(const Fits& fits)
{
    QList<QQuickItem*> found;
    gather(window->contentItem(), fits, found);
    return found;
}
// What can be pressed and says so: a tab, a button, a row.
QQuickItem* named(const QString& name)
{
    const auto found = all([&](QQuickItem* i) { return i->property("landing").isValid() && i->isEnabled() && (i->property("label") == name || i->property("title") == name); });
    return found.isEmpty() ? nullptr : found.last();
}
QString words(QQuickItem* row) { return row->property("option").value<QJSValue>().isUndefined() ? row->property("option").toMap().value(u"text"_s).toString() : row->property("option").value<QJSValue>().property(u"text"_s).toString(); }
QList<QQuickItem*> choices() { return all([](QQuickItem* i) { return i->property("option").isValid() && i->property("can").isValid(); }); }
// Rather than on its way back.
bool open()
{
    for (QQuickItem* c : choices()) if (c->isEnabled()) return true;
    return false;
}
QQuickItem* choice(const QString& text)
{
    for (QQuickItem* c : choices()) if (words(c) == text) return c;
    return nullptr;
}
QPoint middle(QQuickItem* i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); }

void press(QPoint at)
{
    // As a hand does it: there first, and down for a few frames.
    QTest::mouseMove(window, at);
    QTest::mousePress(window, Qt::LeftButton, {}, at);
    QTest::qWait(35);
    QTest::mouseRelease(window, Qt::LeftButton, {}, at);
}
void key(int k, bool pad)
{
    if (!pad) {
        QTest::keyClick(window, Qt::Key(k));
        return;
    }
    emit shell->pads()->navigate(k, true, false);
    emit shell->pads()->navigate(k, false, false);
}

struct List {
    QString page, button;
    QStringList picks; // the ones to press
};
const QList<List> lists = {
    {u"Library"_s, u"Store"_s, {u"Epic Games Store"_s, u"GOG"_s}},
    {u"Library"_s, u"Genre"_s, {u"Action"_s, u"Puzzle"_s, u"Survival"_s}},
    {u"Search"_s, u"Store"_s, {u"Epic Games Store"_s, u"GOG"_s}},
    {u"Search"_s, u"Genre"_s, {u"Action"_s, u"Indie"_s, u"Racing"_s}},
    {u"Settings"_s, u"Resolution"_s, {u"720p"_s, u"1080p"_s, u"1440p"_s}},
    {u"Stream"_s, u"Resolution"_s, {u"720p"_s, u"1080p"_s, u"1440p"_s}},
    {u"Stream"_s, u"Upscaling"_s, {}},
};

} // namespace

class ListsTest : public QObject {
    Q_OBJECT

    QString m_page;
    QHash<QString, QPointer<QQuickItem>> m_buttons;
    QHash<QString, QPoint> m_places;

    void go(const QString& page)
    {
        if (m_page == page) return;
        if (m_page == u"Stream") {
            shell->player()->setMenuOpen(false);
            shell->player()->showFixture(Player::Phase::None, {}, 0, {}, {}, false);
            QTest::qWait(1500);
        }
        if (page == u"Stream") {
            StreamStats s;
            s.width = 2560, s.height = 1440, s.targetFps = 120, s.refreshHz = 120;
            shell->player()->showFixture(Player::Phase::Live, {}, 0, shell->model()->hero(), s, false);
            shell->player()->setMenuOpen(true);
            QTRY_VERIFY(named(u"Sound"_s));
            QTest::qWait(900);
            press(middle(named(u"Stream"_s)));
        } else {
            QTRY_VERIFY(named(page));
            press(middle(named(page)));
            // Settings opens on a page of its own choosing.
            if (page == u"Settings") {
                QTRY_VERIFY(named(u"Stream"_s));
                press(middle(named(u"Stream"_s)));
            }
        }
        m_page = page;
        m_buttons.clear();
        m_places.clear();
        QTest::qWait(900);
        if (QQuickItem* f = page == u"Library" && !named(u"Store"_s) ? named(u"Filter"_s) : nullptr) {
            press(middle(f));
            QTest::qWait(900);
        }
    }
    QQuickItem* button(const List& l)
    {
        auto& b = m_buttons[l.button];
        if (!b) b = named(l.button);
        return b;
    }
    // Closed, and nothing chosen where several can be.
    void clear()
    {
        for (int i = 0; i < 9; ++i) {
            QQuickItem* on = nullptr;
            for (QQuickItem* c : choices()) if (m_page != u"Settings" && m_page != u"Stream" && c->property("checked").toBool()) on = c;
            if (!on) break;
            press(middle(on));
            QTest::qWait(60);
        }
        if (open()) QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(choices().isEmpty());
        QTest::qWait(100);
    }
    // What is chosen now, once all has come to rest.
    QString chosen(const List& l)
    {
        QTest::qWait(600);
        if (m_page == u"Settings" || m_page == u"Stream") return button(l)->property("value").toString();
        QStringList on;
        for (QQuickItem* c : choices()) if (c->property("checked").toBool()) on.append(words(c));
        return !open() ? u"nothing, and it closed"_s : on.isEmpty() ? u"nothing"_s : on.join(u", ");
    }

private slots:
    void initTestCase()
    {
        shell = Shell::instance();
        shell->setStartPage(u"library"_s);
        shell->setWindowed(u"1600x900"_s);
        shell->setDemo();
        shell->model()->useFixtures(u"many"_s);
        auto* engine = new QQmlApplicationEngine(this);
        installImages(engine);
        connect(engine, &QQmlApplicationEngine::objectCreated, this, [](QObject* made) {
            window = qobject_cast<QQuickWindow*>(made);
            if (window) shell->attach(window);
        });
        engine->loadFromModule("Kumori", "Main");
        QVERIFY(window);
        QTRY_VERIFY(window->isExposed());
        window->requestActivate();
        QTest::qWait(1500);
    }

    void early_data()
    {
        QTest::addColumn<int>("list");
        QTest::addColumn<int>("after");
        for (int i = 0; i < lists.size(); ++i)
            for (int after : {0, 50, 100, 150, 200, 300})
                QTest::addRow("%s, %s, %d ms", qPrintable(lists[i].page), qPrintable(lists[i].button), after) << i << after;
    }
    // A press goes to the row that comes to rest there, however early it is.
    void early()
    {
        QFETCH(int, list);
        QFETCH(int, after);
        const List& l = lists[list];
        go(l.page);
        QQuickItem* b = button(l);
        QVERIFY(b);
        QStringList wrong;
        QStringList picks = l.picks;
        for (int i = 0; i < std::max<qsizetype>(1, picks.size()); ++i) {
            // Where they come to rest. In the game's menu that goes by the one in use.
            if (l.page == u"Stream" || !m_places.contains(l.button + l.picks[i])) {
                press(middle(b));
                QTest::qWait(900);
                if (l.picks.isEmpty()) {
                    picks.clear();
                    for (QQuickItem* c : choices()) if (c->property("can").toBool() && !c->property("checked").toBool()) picks = {words(c)};
                }
                QQuickItem* one = choice(picks[i]);
                QVERIFY2(one, qPrintable(picks[i]));
                m_places[l.button + picks[i]] = middle(one);
                clear();
            }
            const QPoint at = m_places[l.button + picks[i]];
            press(middle(b));
            QTest::qWait(after);
            press(at);
            const QString now = chosen(l);
            if (now != picks[i]) wrong.append(picks[i] + u" gave "_s + now);
            clear();
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(u"; "_s)));
    }

    // With the Library's bar open, the keys on Filter or on the sort mark show there.
    void heads_data()
    {
        QTest::addColumn<bool>("pad");
        QTest::addRow("keyboard") << false;
        QTest::addRow("controller") << true;
    }
    void heads()
    {
        QFETCH(bool, pad);
        go(u"Library"_s);
        const auto head = [](const QString& label) {
            const auto found = all([&](QQuickItem* i) { return i->property("landing").isValid() && i->property("label").toString().startsWith(label) && i->property("wide").isValid(); });
            return found.isEmpty() ? nullptr : found.first();
        };
        const auto light = [](QQuickItem* on) {
            double most = 0;
            for (QQuickItem* i : all([](QQuickItem* i) { return i->objectName() == u"headLight"; })) if (i->mapRectToScene(i->boundingRect()).intersects(on->mapRectToScene(on->boundingRect()))) most = std::max(most, i->opacity());
            return most;
        };
        QQuickItem *filter = head(u"Filter"_s), *sort = head(u"Sort"_s);
        QVERIFY(filter && sort);
        QVERIFY(named(u"Store"_s)); // open
        press(middle(sort));
        QTest::qWait(900);
        QVERIFY(named(u"Last Played"_s));
        for (auto [on, away, back] : {std::tuple(filter, Qt::Key_Right, Qt::Key_Left), std::tuple(sort, Qt::Key_Left, Qt::Key_Right)}) {
            on->forceActiveFocus(Qt::OtherFocusReason);
            key(away, pad);
            QTest::qWait(700);
            QVERIFY(!on->hasActiveFocus());
            QVERIFY(light(on) < 0.01);
            key(back, pad);
            QTest::qWait(700);
            QVERIFY(on->hasActiveFocus());
            QVERIFY(light(on) > 0.1);
        }
        press(middle(sort));
        QTest::qWait(900);
    }

    void lights_data()
    {
        QTest::addColumn<int>("list");
        for (int i = 0; i < lists.size(); ++i) QTest::addRow("%s, %s", qPrintable(lists[i].page), qPrintable(lists[i].button)) << i;
    }
    // The row that is pointed at has the highlight, from before its list has quite come to rest.
    void lights()
    {
        QFETCH(int, list);
        const List& l = lists[list];
        go(l.page);
        QQuickItem* b = button(l);
        QVERIFY(b);
        press(middle(b));
        QTest::qWait(900);
        QString one;
        QPoint at;
        for (QQuickItem* c : choices()) if (c->property("can").toBool() && !c->property("checked").toBool()) { one = words(c); at = middle(c); }
        clear();
        press(middle(b));
        for (int i = 0; i < 12; ++i) {
            QTest::qWait(40);
            QTest::mouseMove(window, at - QPoint(12 - i, 0));
        }
        const auto lit = [&] { QQuickItem* c = choice(one); return c && c->property("lit").toBool() && c->property("marked").toBool(); };
        const bool soon = choice(one) && choice(one)->hasActiveFocus();
        QTRY_VERIFY_WITH_TIMEOUT(lit(), 1000);
        QTest::qWait(300);
        const bool stays = lit();
        clear();
        QVERIFY(soon);
        QVERIFY(stays);
    }

    // While one goes back, a press on another row opens the list of that one, wherever the rows of
    // the first pass under the pointer on their way.
    void next()
    {
        go(u"Settings"_s);
        QQuickItem *b = named(u"Resolution"_s), *other = named(u"Upscaling"_s);
        QVERIFY(b && other);
        QStringList wrong;
        for (int after : {10, 30, 50, 70, 90, 120, 160}) {
            press(middle(b));
            QTest::qWait(900);
            for (QQuickItem* c : choices()) if (c->property("can").toBool() && !c->property("checked").toBool()) { press(middle(c)); break; }
            const QPoint at = other->mapToScene(QPointF(other->width() - 60, other->height() / 2)).toPoint();
            for (int i = 0; i <= after / 10; ++i) {
                QTest::qWait(10);
                QTest::mouseMove(window, at - QPoint(after / 10 - i, 0));
            }
            press(at);
            QTest::qWait(700);
            QStringList now;
            for (QQuickItem* c : choices()) now.append(words(c));
            if (now != QStringList{u"Standard"_s, u"Enhanced"_s} || window->activeFocusItem()->property("label").isNull()) wrong.append(QString::number(after) + u" ms: "_s + now.join(u", "));
            clear();
        }
        QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join(u"; "_s)));
    }

    // Choosing a mode writes several settings, and none of the modes fits in between them. That is not shown.
    void mode()
    {
        go(u"Settings"_s);
        shell->settings()->saveProfile(u"AveryLongProfileNameForTheLiving"_s); // as long as they get
        QQuickItem* b = named(u"Mode"_s);
        QVERIFY(b);
        QString was = b->property("value").toString();
        for (const QString& next : {u"Balanced"_s, u"Cinematic"_s, u"AveryLongProfileNameForTheLiving"_s, u"Balanced"_s, u"Balanced"_s, u"Data Saver"_s}) {
            press(middle(b));
            QTest::qWait(900);
            QQuickItem* c = choice(next);
            QVERIFY2(c, qPrintable(next));
            press(middle(c));
            QCOMPARE(b->property("before").toString(), was == next ? QString() : was);
            QCOMPARE(b->property("value").toString(), next);
            QTRY_VERIFY(choices().isEmpty());
            QTest::qWait(100);
            was = next;
        }
    }

    void keys_data()
    {
        QTest::addColumn<int>("list");
        QTest::addColumn<int>("after");
        QTest::addColumn<bool>("pad");
        for (bool pad : {false, true})
            for (int i = 0; i < lists.size(); ++i)
                for (int after : {0, 50, 150})
                    QTest::addRow("%s, %s, %d ms, %s", qPrintable(lists[i].page), qPrintable(lists[i].button), after, pad ? "controller" : "keyboard") << i << after << pad;
    }
    // Opened with the pointer resting where its rows will pass, and gone on with from the keys.
    void keys()
    {
        QFETCH(int, list);
        QFETCH(int, after);
        QFETCH(bool, pad);
        const List& l = lists[list];
        go(l.page);
        QQuickItem* b = button(l);
        QVERIFY(b);
        press(middle(b));
        QTest::qWait(1000);
        QStringList can;
        int start = 0;
        for (QQuickItem* c : choices()) if (c->property("can").toBool()) {
            if (c->property("checked").toBool()) start = can.size();
            can.append(words(c));
        }
        clear();
        const bool last = start + 1 >= can.size();
        press(middle(b));
        QTest::qWait(after);
        key(last ? Qt::Key_Up : Qt::Key_Down, pad);
        key(Qt::Key_Return, pad);
        const QString now = chosen(l);
        clear();
        QCOMPARE(now, can[start + (last ? -1 : 1)]);
    }
};

int main(int argc, char** argv)
{
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_OFFSCREEN_NO_GLX", "1"); // or it says that it has an X11 display, and has none
    // Nothing of the one who runs it is read or changed.
    QTemporaryDir home;
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_STATE_HOME", "APPDATA", "LOCALAPPDATA"}) qputenv(name, home.path().toLocal8Bit());
    QCoreApplication::setApplicationName(u"kumori-lists-test"_s);
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Null);
    QGuiApplication app(argc, argv);
    for (const QString& f : QDir(u":/assets/fonts"_s).entryList({u"*.ttf"_s})) QFontDatabase::addApplicationFont(u":/assets/fonts/"_s + f);
    QGuiApplication::setFont(QFont(u"Kumori Text"_s));
    ListsTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "lists_test.moc"
