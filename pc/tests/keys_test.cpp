// Who has the keys after a stream stopped, and in the in-game menu, in the app's own interface with made-up games. Nothing is
// drawn, so no screen or graphics driver is needed.

#include "app/Player.h"
#include "ui/Images.h"
#include "ui/Shell.h"

#include <QGuiApplication>
#include <QNetworkProxy>
#include <QQmlApplicationEngine>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace kumori;
using namespace Qt::StringLiterals;
using Phase = Player::Phase;

class KeysTest : public QObject {
    Q_OBJECT

    QQmlApplicationEngine m_engine;
    QQuickWindow* m_window = nullptr;
    Shell* m_shell = nullptr;
    Player* m_player = nullptr;

    static constexpr int Gone = 700; // by then a page that was closed has faded and is no more

    // What the lit button says. A button is what has both.
    QString lit() const
    {
        const auto* i = m_window->activeFocusItem();
        return i && i->property("label").isValid() && i->isEnabled() ? i->property("text").toString() : QString();
    }
    void press(int key, bool pad)
    {
        if (!pad) return QTest::keyClick(m_window, Qt::Key(key));
        // As a controller's buttons come in.
        emit m_shell->pads()->navigate(key, true, false);
        emit m_shell->pads()->navigate(key, false, false);
    }
    void show(Phase phase, bool failed = false)
    {
        m_player->showFixture(phase, failed ? u"No connection."_s : u"Requesting a rig"_s, 0, m_shell->model()->hero(), {}, failed);
    }
    // A try that fails after so many ms.
    void fail(int after)
    {
        show(Phase::Starting);
        if (after) QTest::qWait(after);
        show(Phase::Ended, true);
    }

    // The topmost with this name that can be used.
    QQuickItem* named(const QString& name, QQuickItem* in = nullptr) const
    {
        if (!in) in = m_window->contentItem();
        if (!in->isVisible() || !in->isEnabled()) return nullptr;
        const auto inside = in->childItems();
        for (auto c = inside.crbegin(); c != inside.crend(); ++c) if (auto* i = named(name, *c)) return i;
        return in->property("landing").isValid() && (in->property("label") == name || in->property("title") == name) ? in : nullptr;
    }
    QPoint middle(const QString& name) const
    {
        const auto* i = named(name);
        return i ? i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint() : QPoint(-1, -1);
    }
    void click(QPoint at)
    {
        QTest::mouseMove(m_window, at);
        QTest::mousePress(m_window, Qt::LeftButton, {}, at);
        QTest::qWait(35);
        QTest::mouseRelease(m_window, Qt::LeftButton, {}, at);
    }
    void menu()
    {
        show(Phase::Live);
        m_player->setMenuOpen(true);
        QTRY_VERIFY(named(u"Reconnect"_s));
        QTest::qWait(Gone);
    }
    void noMenu()
    {
        m_player->setMenuOpen(false);
        QTest::qWait(Gone);
        show(Phase::Ended, true);
        m_player->dismiss();
        QTest::qWait(Gone);
    }
    // How strong the highlight of the menu's rows is.
    double highlight(QQuickItem* in = nullptr) const
    {
        if (!in) in = named(u"Reconnect"_s);
        for (; in; in = in->parentItem())
            for (const auto* c : in->childItems())
                if (c->property("strength").isValid() && c->property("carried").isValid()) return c->property("shape").value<QQuickItem*>()->opacity();
        return -1;
    }

private slots:
    void initTestCase()
    {
        m_shell = Shell::instance();
        m_player = m_shell->player();
        m_shell->setDemo();
        m_shell->setWindowed(u"1280x720"_s);
        m_shell->model()->useFixtures(u"running"_s);
        installImages(&m_engine);
        m_engine.loadFromModule("Kumori", "Main");
        QVERIFY(!m_engine.rootObjects().isEmpty());
        m_window = qobject_cast<QQuickWindow*>(m_engine.rootObjects().first());
        QVERIFY(m_window);
        m_shell->attach(m_window);
        m_window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(m_window));
        QTRY_VERIFY_WITH_TIMEOUT(m_window->activeFocusItem() && m_window->activeFocusItem() != m_window->contentItem(), 8000); // Home has them
    }

    void triedAgain_data()
    {
        QTest::addColumn<int>("after");
        QTest::addColumn<int>("times");
        QTest::addColumn<bool>("pad");
        for (const bool pad : {false, true})
            for (const int after : {0, 60, 150, 240, 300, 700})
                for (const int times : {1, 2})
                    QTest::addRow("%s, %d ms, %d", pad ? "controller" : "keyboard", after, times) << after << times << pad;
    }
    // Try Again is lit however soon the new try fails, stays lit, and the others can be reached from it.
    void triedAgain()
    {
        QFETCH(int, after);
        QFETCH(int, times);
        QFETCH(bool, pad);
        QPointer<QQuickItem> home = m_window->activeFocusItem();
        fail(20);
        QTRY_COMPARE(lit(), u"Try Again"_s);
        QTest::qWait(Gone); // or the page for waiting would only be used again
        for (int i = 0; i < times; ++i) {
            fail(after);
            QTRY_COMPARE_WITH_TIMEOUT(lit(), u"Try Again"_s, 100);
        }
        QTest::qWait(Gone); // until the page for waiting has gone, which hands the keys back
        QCOMPARE(lit(), u"Try Again"_s);
        press(Qt::Key_Left, pad);
        QCOMPARE(lit(), u"Close"_s);
        press(Qt::Key_Right, pad);
        QCOMPARE(lit(), u"Try Again"_s);
        press(Qt::Key_Up, pad);
        QVERIFY(lit() != u"Try Again"_s && !lit().isEmpty());
        press(Qt::Key_Down, pad);
        press(Qt::Key_Escape, pad);
        QCOMPARE(m_player->phase(), Phase::None);
        QTRY_COMPARE(m_window->activeFocusItem(), home.data()); // back to where Play was pressed
        QTest::qWait(Gone);
        QCOMPARE(m_window->activeFocusItem(), home.data());
    }

    // Closed, and another game that fails while the first one's page is still fading.
    void another()
    {
        for (const int after : {300, 420}) {
            fail(20);
            QTest::qWait(Gone);
            m_player->dismiss();
            QTest::qWait(after);
            fail(20);
            QTest::qWait(Gone);
            QCOMPARE(lit(), u"Try Again"_s);
            m_player->dismiss();
            QTest::qWait(Gone);
        }
    }

    // Pressed for real, with the player's own answer.
    void pressed_data()
    {
        QTest::addColumn<bool>("pad");
        QTest::newRow("keyboard") << false;
        QTest::newRow("controller") << true;
    }
    void pressed()
    {
        QFETCH(bool, pad);
        fail(20);
        QTest::qWait(Gone);
        for (int i = 0; i < 2; ++i) {
            QSignalSpy phases(m_player, &Player::phaseChanged);
            press(Qt::Key_Return, pad);
            QTRY_VERIFY(!phases.isEmpty() && m_player->phase() == Phase::Ended);
            QTRY_COMPARE(lit(), u"Try Again"_s);
            QTest::qWait(Gone);
            QCOMPARE(lit(), u"Try Again"_s);
        }
        press(Qt::Key_Escape, pad);
        QTest::qWait(Gone);
    }

    // The other way round: a new try that is still going after a quick failure can be called off.
    void waiting()
    {
        fail(400);
        QTest::qWait(Gone);
        show(Phase::Starting);
        QTest::qWait(400);
        show(Phase::Ended, true);
        QTest::qWait(60);
        show(Phase::Starting);
        QTRY_COMPARE_WITH_TIMEOUT(lit(), u"Cancel"_s, 100);
        QTest::qWait(Gone);
        QCOMPARE(lit(), u"Cancel"_s);
        press(Qt::Key_Return, false);
        QCOMPARE(m_player->phase(), Phase::None);
        QTest::qWait(Gone);
    }

    // With the game still on in the cloud there are four buttons.
    void stillOn()
    {
        for (const int after : {0, 150, 600}) {
            Game on = m_shell->model()->hero();
            on.id = u"session|s1"_s; // one of the made-up sessions
            m_player->play(on);
            QTRY_COMPARE(m_player->phase(), Phase::Ended);
            QVERIFY(m_player->holdsSession());
            fail(after);
            QTest::qWait(Gone);
            QCOMPARE(lit(), u"Try Again"_s);
            press(Qt::Key_Up, false);
            QCOMPARE(lit(), u"End Game"_s);
            press(Qt::Key_Down, false);
            QCOMPARE(lit(), u"Try Again"_s);
            m_player->dismiss();
            QTest::qWait(Gone);
        }
    }

    // "End this game?" was called off, and is asked again before it has faded.
    void askedAgain_data()
    {
        QTest::addColumn<int>("after");
        QTest::addColumn<int>("by");
        for (const int after : {0, 60, 120, 200})
            for (const int by : {0, 1, 2}) QTest::addRow("%s, %d ms", by == 0 ? "pointer" : by == 1 ? "keyboard" : "controller", after) << after << by;
    }
    void askedAgain()
    {
        QFETCH(int, after);
        QFETCH(int, by);
        menu();
        const QPoint end = middle(u"End Game"_s);
        const auto off = [&] { if (by) press(Qt::Key_Escape, by == 2); else click(end); }; // beside the question
        const auto on = [&] { if (by) press(Qt::Key_Return, by == 2); else click(end); };
        if (by) {
            QTest::mouseMove(m_window, QPoint(m_window->width() - 4, m_window->height() / 2)); // out of its way
            QTest::qWait(300);
            named(u"End Game"_s)->forceActiveFocus();
        }
        on();
        QTRY_VERIFY(named(u"Cancel"_s));
        QTest::qWait(Gone);
        QVERIFY(!by || lit() == u"Cancel");
        off();
        QTest::qWait(after);
        on();
        QTest::qWait(Gone);
        QVERIFY(named(u"Cancel"_s));
        QVERIFY(!by || lit() == u"Cancel"); // the pointer here never leaves the row, as a real one does under the question
        // Left alone it goes, and Cancel pressed twice is no new question.
        named(u"Cancel"_s)->forceActiveFocus();
        press(Qt::Key_Return, by == 2);
        QTest::qWait(60);
        press(Qt::Key_Return, by == 2);
        QTest::qWait(Gone);
        QVERIFY(!named(u"Cancel"_s));
        QCOMPARE(m_player->phase(), Phase::Live);
        QVERIFY(m_player->menuOpen());
        noMenu();
    }

    // The highlight of a row does not stay behind over the next page.
    void highlightGoesWithItsPage()
    {
        menu();
        const QPoint row = middle(u"Reconnect"_s), tab = middle(u"Sound"_s);
        QTest::mouseMove(m_window, row - QPoint(9, 0));
        QTest::mouseMove(m_window, row);
        QTRY_VERIFY(highlight() > 0.95);
        QQuickItem* in = named(u"Reconnect"_s);
        QTest::mouseMove(m_window, tab);
        QTest::mouseClick(m_window, Qt::LeftButton, {}, tab);
        QTest::qWait(140);
        QVERIFY2(highlight(in) < 0.25, qPrintable(QString::number(highlight(in))));
        noMenu();
    }

    // Nothing may be asked of a page that is being taken down.
    void init() { QTest::failOnWarning(QRegularExpression(u"invalid context"_s)); }
    // One that went wrong leaves nothing behind for the next.
    void cleanup()
    {
        if (!m_player || m_player->phase() == Phase::None) return;
        show(Phase::Ended, true);
        m_player->dismiss();
        QTest::qWait(Gone);
    }
    void cleanupTestCase() { if (m_window) m_window->close(); }
};

int main(int argc, char** argv)
{
    static QTemporaryDir home; // none of the settings on this computer
    for (const char* name : {"HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "APPDATA", "LOCALAPPDATA"}) qputenv(name, home.path().toUtf8());
    if (!qEnvironmentVariableIsSet("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "offscreen");
    qputenv("QT_QPA_OFFSCREEN_NO_GLX", "1"); // or it says it has an X display, and has none
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    QGuiApplication::setApplicationName(u"kumori-keys-test"_s);
    QGuiApplication::setOrganizationName(u"kumori-keys-test"_s);
    QGuiApplication app(argc, argv);
    QGuiApplication::setQuitOnLastWindowClosed(false);
    // Nothing asked for leaves this computer: every request fails at once.
    QNetworkProxy::setApplicationProxy(QNetworkProxy(QNetworkProxy::HttpProxy, u"127.0.0.1"_s, 1));
    KeysTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "keys_test.moc"
