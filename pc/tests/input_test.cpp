#include "input/CursorProtocol.h"
#include "input/InputCore.h"
#include "input/KeyboardLayout.h"

#include <QBuffer>
#include <QTest>

#include "input/PlaceCodes.h"

using namespace kumori;
using namespace std::chrono_literals;

namespace {

struct Rig : InputLink {
    Route way = Route::WebRtc;
    int version = 3;
    bool full = false;
    std::uint64_t now = 0;
    std::vector<std::pair<Lane, QByteArray>> sent;
    std::vector<std::pair<std::uint16_t, QByteArray>> commands;
    std::vector<Lane> lanes; // of the commands

    Route route() const override { return way; }
    int protocolVersion() const override { return version; }
    std::uint64_t clockMicros() const override { return now; }
    bool send(Lane lane, std::span<const std::uint8_t> m) override
    {
        if (full) return false;
        sent.emplace_back(lane, QByteArray(reinterpret_cast<const char*>(m.data()), qsizetype(m.size())));
        return true;
    }
    bool sendCommand(Lane lane, std::uint16_t code, std::span<const std::uint8_t> p) override
    {
        if (full) return false;
        lanes.push_back(lane);
        commands.emplace_back(code, QByteArray(reinterpret_cast<const char*>(p.data()), qsizetype(p.size())));
        return true;
    }
    void onCursor(CursorHandler) override {}

    // The records of WebRTC messages, as "type:fields" up to where the padding starts.
    QStringList heard()
    {
        QStringList out;
        for (const auto& [lane, m] : sent) {
            const auto* b = reinterpret_cast<const std::uint8_t*>(m.constData()) + (m[9] == 0x21 ? 12 : 10);
            const auto s16 = [b](int at) { return int(std::int16_t(b[at] << 8 | b[at + 1])); };
            switch (b[0]) {
            case 3: out << QString("down %1 mod %2").arg(s16(4), 0, 16).arg(s16(6)); break;
            case 4: out << QString("up %1 mod %2").arg(s16(4), 0, 16).arg(s16(6)); break;
            case 5: out << QString("at %1,%2 of %3x%4").arg(s16(4)).arg(s16(6)).arg(s16(10)).arg(s16(12)); break;
            case 7: out << QString("by %1,%2").arg(s16(4)).arg(s16(6)); break;
            case 8: out << QString("press %1").arg(b[4]); break;
            case 9: out << QString("release %1").arg(b[4]); break;
            case 10: out << QString("wheel %1").arg(s16(6)); break;
            case 19: out << QString("locks %1").arg(b[4], 0, 16); break;
            default: out << QString("type %1").arg(b[0]);
            }
        }
        sent.clear();
        return out;
    }
};

struct Screen : PointerBackend {
    QStringList did;
    PointerImage image;

    void showShape(PointerShape s) override { did << QString("shape %1").arg(int(s)); }
    void showImage(const PointerImage& i, double) override
    {
        image = i;
        did << "image";
    }
    void hide() override { did << "hide"; }
    void release() override { did << "release"; }
    void lock() override { did << "lock"; }
    void unlock(std::optional<QPointF> at) override
    {
        did << (at ? QString("unlock %1,%2").arg(at->x()).arg(at->y()) : "unlock");
    }
    void grabKeyboard(bool) override {}
    void post(std::function<void()> work) override { work(); }
    QStringList take() { return std::exchange(did, {}); }
};

QByteArray png(int size, QColor color = Qt::red)
{
    QImage image(size, size, QImage::Format_ARGB32);
    image.fill(color);
    QByteArray file;
    QBuffer buffer(&file);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    return file;
}

QByteArray u16(int v) { return QByteArray(1, char(v)) + char(v >> 8); }
QByteArray u32(quint32 v) { return u16(int(v & 0xffff)) + u16(int(v >> 16)); }

QByteArray channelMessage(bool custom, int id, QPoint hot, const QByteArray& file, std::optional<QPoint> at = {}, int scale = 0)
{
    const QByteArray mime = "image/png", text = file.toBase64();
    QByteArray m;
    m.append(char(custom)).append(char(id)).append(char(hot.x())).append(char(hot.y())).append(char(mime.size()));
    m += mime + u16(int(text.size())) + text;
    if (at)
        m += u16(at->x()) + u16(at->y());
    if (scale)
        m += u16(scale);
    return m;
}

// As a native rig writes them: 32 bit, the oldest header, the bottom row first.
QByteArray bmp(const QImage& image)
{
    const int w = image.width(), h = image.height();
    QByteArray file = "BM" + u32(54 + w * h * 4) + u32(0) + u32(54) + u32(40) + u32(w) + u32(h) + u16(1) + u16(32) + u32(0)
                      + u32(w * h * 4) + QByteArray(16, '\0');
    for (int y = h; y-- > 0;)
        for (int x = 0; x < w; ++x)
            file += u32(image.pixel(x, y));
    return file;
}

QByteArray bitmapMessage(quint32 id, QPoint hot, const QByteArray& file, const QByteArray& ending = {})
{
    return u32(id) + u16(int(file.size())) + u16(1) + u16(hot.x()) + u16(hot.y()) + file + ending;
}

std::span<const std::uint8_t> span(const QByteArray& b)
{
    return {reinterpret_cast<const std::uint8_t*>(b.constData()), std::size_t(b.size())};
}

struct Game {
    Screen screen;
    std::shared_ptr<Rig> rig = std::make_shared<Rig>();
    std::vector<StreamAction> actions;
    int unknown = 0;
    std::optional<QPointF> drawn; // a controller's pointer
    InputCore core{screen, {.action = [this](StreamAction a, std::uint32_t) { actions.push_back(a); },
                            .activeChanged = [](bool) {},
                            .relativeChanged = [](bool) {},
                            .activity = [] {},
                            .unknownPointer = [this](auto) { ++unknown; },
                            .steered = [this](std::optional<QPointF> at, PointerShape, const PointerImage&) { drawn = at; }},
                   [this] { return now; }};
    InputCore::Clock::time_point now{1h};

    explicit Game(InputLink::Route route = InputLink::Route::WebRtc)
    {
        rig->way = route;
        core.setLink(rig);
        core.setPicture({100, 50, 1280, 720}, {1920, 1080}, 1);
        core.focusChanged(true);
        settle();
    }
    void settle()
    {
        core.flush(now += 10ms);
    }
    void clear()
    {
        rig->sent.clear();
        rig->commands.clear();
        screen.did.clear();
    }
    void system(int id, std::optional<QPoint> at = {})
    {
        core.cursorMessage(InputLink::CursorSource::Channel, span(channelMessage(false, id, {}, {}, at)));
    }
    // Hidden for longer than a gap.
    void mouseLook()
    {
        system(0);
        core.flush(now += 1s);
    }
};

} // namespace

class InputTest : public QObject {
    Q_OBJECT

private slots:
    // Mouse mode on a controller, over a launcher that shows its pointer.
    void controllerAsMouse()
    {
        Game g;
        g.system(1);
        g.core.pointerAt({100, 50});
        g.settle();
        g.clear();
        g.core.setSteered(true);
        QCOMPARE(g.drawn, QPointF(100, 50));
        QCOMPARE(g.screen.take(), QStringList{"hide"});
        // The game's pixels are smaller than the window's.
        g.core.steer(150, 75);
        g.settle();
        QCOMPARE(g.drawn, QPointF(200, 100));
        QVERIFY(g.rig->heard().join(' ').contains("to 150,75"));
        g.clear();
        g.core.button(MouseButton::Left, true);
        g.core.button(MouseButton::Left, false);
        qInfo() << g.rig->heard();
        QVERIFY(g.rig->heard().first().contains("150,75")); // the click says where
        // It stops at the edge.
        g.core.steer(9000, -9000);
        QCOMPARE(g.drawn, QPointF(1380, 50));
        // A mouse at rest does not take it back, one that moves does.
        g.core.pointerAt({100.5, 50});
        QCOMPARE(g.drawn, QPointF(1380, 50));
        g.core.pointerAt({300, 200});
        QVERIFY(!g.drawn);
        // In mouse-look it is bare movement.
        g.mouseLook();
        g.clear();
        g.core.steer(30, 15);
        g.settle();
        QCOMPARE(g.rig->heard(), QStringList{"by 30,15"});
        QVERIFY(!g.drawn);
    }

    // Without a mouse in the window it starts in the middle.
    void controllerWithoutMouse()
    {
        Game g;
        g.system(1);
        g.core.setSteered(true);
        QCOMPARE(g.drawn, QPointF(740, 410));
        g.core.setMenuOpen(true);
        QVERIFY(!g.drawn);
        g.core.setMenuOpen(false);
        QCOMPARE(g.drawn, QPointF(740, 410));
        g.core.setSteered(false);
        QVERIFY(!g.drawn);
    }

    void channelCursor()
    {
        const auto m = readChannelCursor(span(channelMessage(true, 7, {3, 4}, png(32), QPoint(32768, 65535), 150)));
        QVERIFY(m && m->custom && m->image);
        QCOMPARE(m->id, 7u);
        QCOMPARE(m->image->pixels.size(), QSize(32, 32));
        QCOMPARE(m->image->hotspot, QPoint(3, 4));
        QCOMPARE(m->image->scale, 1.5);
        QCOMPARE(m->position->second, 65535);
        const QByteArray whole = channelMessage(true, 7, {3, 4}, png(8));
        for (qsizetype n = 0; n < whole.size(); ++n)
            QVERIFY(!readChannelCursor(span(whole.first(n))));
    }

    void systemCursor()
    {
        // As a real rig sent it. The last byte is about the window, so 0 there hides nothing.
        for (const char* ending : {"01", "00", ""}) {
            const auto m = readSystemCursor(span(QByteArray::fromHex(QByteArray("010000000c801680") + ending)));
            QVERIFY(m && m->position);
            QCOMPARE(m->id, 1u);
            QCOMPARE(m->position->first, 0x800c);
            QCOMPARE(m->position->second, 0x8016);
        }
    }

    void bitmapCursor()
    {
        QImage image(44, 44, QImage::Format_ARGB32);
        image.fill(Qt::transparent);
        image.setPixel(0, 0, qRgba(255, 0, 0, 255));
        image.setPixel(1, 0, qRgba(0, 255, 0, 128));
        // The sizes and first bytes of a real one.
        const QByteArray start = QByteArray::fromHex("ed030000761e010000000000424d761e00000000000036000000280000002c0000002c00000001002000");
        const QByteArray real = bitmapMessage(1005, {0, 0}, bmp(image), QByteArray::fromHex("016400"));
        QCOMPARE(real.size(), 7813);
        QVERIFY(real.startsWith(start));
        auto m = readBitmapCursor(span(real));
        QVERIFY(m && m->custom && m->image && !m->position && !m->endsMouseLook);
        QCOMPARE(m->id, 1005u);
        QCOMPARE(m->image->scale, 1.0);
        QCOMPARE(m->image->pixels.pixel(0, 0), qRgba(255, 0, 0, 255));
        QCOMPARE(qAlpha(m->image->pixels.pixel(1, 0)), 128);
        QCOMPARE(qAlpha(m->image->pixels.pixel(0, 43)), 0);

        const QByteArray placed = bitmapMessage(9, {3, 4}, bmp(image.copy(0, 0, 8, 8)), QByteArray::fromHex("a349d472019600"));
        m = readBitmapCursor(span(placed));
        QVERIFY(m && m->image && m->position && m->endsMouseLook);
        QCOMPARE(m->image->hotspot, QPoint(3, 4));
        QCOMPARE(m->image->scale, 1.5);
        QCOMPARE(m->position->first, 0x49a3);
        for (qsizetype n = 0; n < placed.size() - 7; ++n)
            QVERIFY(!readBitmapCursor(span(placed.first(n))));

        // Without an image, also as a real rig sent it.
        m = readBitmapCursor(span(QByteArray::fromHex("e80300000000a349d47200")));
        QVERIFY(m && m->custom && !m->image && m->position && m->endsMouseLook);
        QCOMPARE(m->id, 1000u);
        QCOMPARE(m->position->first, 0x49a3);
        QCOMPARE(m->position->second, 0x72d4);

        const auto unread = [](const QByteArray& message) {
            const auto m = readBitmapCursor(span(message));
            return m && m->image && m->image->pixels.isNull();
        };
        QVERIFY(unread(bitmapMessage(9, {}, "not an image")));
        QVERIFY(unread(bitmapMessage(9, {8, 0}, bmp(image.copy(0, 0, 8, 8))))); // points from outside
        // Broken headers: a size that would take gigabytes, more pixels than there are, and pixels that
        // begin behind the end.
        const QByteArray small = bmp(image.copy(0, 0, 8, 8));
        QVERIFY(unread(bitmapMessage(9, {}, QByteArray(small).replace(18, 8, u32(30000) + u32(30000)))));
        QVERIFY(unread(bitmapMessage(9, {}, QByteArray(small).replace(18, 8, u32(513) + u32(1)))));
        for (const auto& broken : {QByteArray(small).replace(22, 4, u32(400)), QByteArray(small).replace(10, 4, u32(0xfffffff0)), small.chopped(1), small.first(54)}) {
            const auto m = readBitmapCursor(span(bitmapMessage(9, {}, broken)));
            QVERIFY(m && m->image);
        }
        // A scale no Windows has.
        m = readBitmapCursor(span(bitmapMessage(9, {}, small, QByteArray::fromHex("a349d472010100"))));
        QVERIFY(m && m->image);
        QCOMPARE(m->image->scale, 1.0);
        QVERIFY(!readBitmapCursor(span(QByteArray(200, 'q'))));
    }

    void bitmapsWithoutAlpha()
    {
        const auto corner = [](const QByteArray& file) {
            const auto m = readBitmapCursor(span(bitmapMessage(9, {}, file)));
            return m && m->image ? m->image->pixels.pixel(0, 0) : 0x12345678u;
        };
        QImage image(8, 8, QImage::Format_ARGB32);
        image.fill(qRgba(255, 0, 0, 0)); // colours, and a fourth byte nobody filled in
        QCOMPARE(corner(bmp(image)), qRgba(255, 0, 0, 255));
        image.fill(Qt::transparent); // a game hides its pointer like this
        QCOMPARE(corner(bmp(image)), qRgba(0, 0, 0, 0));
        QByteArray file; // 24 bit
        QBuffer buffer(&file);
        buffer.open(QIODevice::WriteOnly);
        image = QImage(8, 8, QImage::Format_RGB32);
        image.fill(Qt::red);
        QVERIFY(image.save(&buffer, "BMP"));
        QCOMPARE(corner(file), qRgba(255, 0, 0, 255));
    }

    void imagesAreSentOnceAndKept()
    {
        Game g;
        const auto say = [&](const QByteArray& m) { g.core.cursorMessage(InputLink::CursorSource::Channel, span(m)); };
        say(channelMessage(true, 1, {1, 1}, png(16, Qt::red)));
        say(channelMessage(true, 2, {2, 2}, png(20, Qt::blue)));
        g.clear();
        say(channelMessage(true, 1, {0, 0}, {}));
        QCOMPARE(g.screen.take(), QStringList{"image"});
        QCOMPARE(g.screen.image.pixels.width(), 16);
        QCOMPARE(g.screen.image.hotspot, QPoint(1, 1));
        say(channelMessage(true, 99, {0, 0}, {})); // never sent: better the arrow than the wrong one
        QCOMPARE(g.screen.take(), QStringList{"shape 1"});
        say(channelMessage(true, 3, {0, 0}, "not an image"));
        QCOMPARE(g.screen.take().last(), "shape 1");
        g.system(2);
        say(channelMessage(true, 3, {0, 0}, {})); // and still not one when it is only named
        QCOMPARE(g.screen.take(), (QStringList{"shape 2", "shape 1"}));
        say(channelMessage(true, 4, {0, 0}, png(16, Qt::transparent)));
        QCOMPARE(g.screen.take(), QStringList{"hide"});
        QVERIFY(!g.core.relative());
    }

    void messagesBeforeAnyoneListensAreKept()
    {
        CursorInbox inbox;
        std::vector<std::size_t> got;
        const auto say = [&](qsizetype n) { inbox.take(InputLink::CursorSource::Channel, span(QByteArray(n, 'x'))); };
        say(1);
        say(2);
        inbox.listen([&](auto, auto bytes) { got.push_back(bytes.size()); });
        say(3);
        QCOMPARE(got, (std::vector<std::size_t>{1, 2, 3}));
        inbox.listen({}); // the stream is over
        say(4);
        inbox.listen([&](auto, auto bytes) { got.push_back(bytes.size()); });
        QCOMPARE(got.size(), 3u);
    }

    void theLastPlaceArrivesForCertain()
    {
        Game g(InputLink::Route::Nvst);
        g.clear();
        g.core.pointerAt({740, 410});
        const auto wake = g.core.flush(g.now += 10ms);
        QCOMPARE(g.rig->lanes.back(), InputLink::Lane::Newest);
        QCOMPARE(*wake, g.now + 40ms);
        const auto place = std::exchange(g.rig->commands, {}).back().second;
        g.core.flush(g.now += 39ms);
        QVERIFY(g.rig->commands.empty());
        QVERIFY(!g.core.flush(g.now += 1ms));
        QCOMPARE(g.rig->commands.size(), 1u);
        QCOMPARE(g.rig->commands.back().second, place);
        QCOMPARE(g.rig->lanes.back(), InputLink::Lane::Ordered);
        g.core.flush(g.now += 1s);
        QCOMPARE(g.rig->commands.size(), 1u);
    }

    // Takes hold of something with the left button and lets go of it 300 further to the right.
    static void drag(Game& g)
    {
        g.core.pointerAt({740, 410});
        g.core.button(MouseButton::Left, true);
        g.core.pointerAt({1040, 410});
        g.core.button(MouseButton::Left, false);
        g.settle();
        g.clear();
    }

    void droppingAWindowDoesNotHideThePointer()
    {
        Game g;
        drag(g);
        g.now += 100ms;
        g.system(0);
        QVERIFY(g.screen.take().isEmpty());
        g.core.pointerAt({1060, 420}); // still follows the hand, and the rig hears it as movement
        g.settle();
        QCOMPARE(g.rig->heard(), QStringList{"by 30,15"});
        g.system(1, QPoint(0, 0)); // where it was is old news by now
        QCOMPARE(g.screen.take(), QStringList{"shape 1"});
        g.settle();
        QCOMPARE(g.rig->heard(), QStringList{"at 1440,555 of 1920x1080"});
    }

    void mouseLookAfterADropStillComes()
    {
        Game g;
        drag(g);
        g.system(0);
        QCOMPARE(*g.core.flush(g.now), g.now + 1s);
        QVERIFY(g.screen.take().isEmpty());
        g.core.flush(g.now += 1s);
        QCOMPARE(g.screen.take(), (QStringList{"hide", "lock"}));

        Game keys; // with the bag closed by a key
        drag(keys);
        keys.system(0);
        keys.core.key(KEY_I, 'I', true, 0);
        QCOMPARE(keys.screen.take(), (QStringList{"hide", "lock"}));

        Game look; // or the camera turned at once
        drag(look);
        look.core.button(MouseButton::Right, true);
        look.system(0);
        look.core.flush(look.now += 50ms);
        QCOMPARE(look.screen.take(), (QStringList{"hide", "lock"}));
    }

    // A game that has been in mouse-look is not the rig's desktop, so nothing is held back any more.
    void afterRealMouseLookItComesAtOnce()
    {
        Game g;
        g.core.pointerAt({740, 410});
        g.system(0);
        g.core.flush(g.now += 700ms);
        QCOMPARE(g.screen.take().last(), QString("lock"));
        for (int i = 0; i < 30; ++i) {
            g.core.pointerBy(20, 0);
            g.core.flush(g.now += 100ms);
        }
        g.system(1, QPoint(0, 0));
        g.now += 5s;
        g.settle();
        g.clear();
        g.system(0);
        QVERIFY(g.screen.take().isEmpty());
        g.core.pointerAt({750, 420}); // the camera turns from the first movement on
        g.core.flush(g.now += 10ms);
        QVERIFY(!g.rig->heard().isEmpty());
        g.core.flush(g.now += 40ms);
        QCOMPARE(g.screen.take(), (QStringList{"hide", "lock"}));

        Game launcher; // hidden for as long, but nobody turned anything
        launcher.mouseLook();
        launcher.now += 5s;
        launcher.system(1);
        launcher.clear();
        launcher.system(0);
        launcher.core.flush(launcher.now += 600ms);
        QVERIFY(launcher.screen.take().isEmpty());
    }

    // A real game did this up to five times a second while its settings were dragged.
    void blinksWhileDraggingLeaveThePointerAlone()
    {
        Game g;
        g.core.pointerAt({740, 410});
        g.core.button(MouseButton::Left, true);
        g.settle();
        g.clear();
        for (int i = 1; i <= 5; ++i) {
            g.system(0);
            g.core.pointerAt({740.0 + 20 * i - 10, 410});
            g.core.flush(g.now += 9ms);
            g.system(1, QPoint(0, 0));
            g.core.pointerAt({740.0 + 20 * i, 410});
            g.core.flush(g.now += 60ms);
        }
        QVERIFY(!g.screen.did.contains("lock"));
        QVERIFY(std::ranges::none_of(g.screen.did, [](const QString& d) { return d.startsWith("unlock"); }));
        QCOMPARE(g.rig->heard().last(), QString("at 1110,540 of 1920x1080"));
    }

    // A launcher on a real rig did this six times while it started, with the mouse at rest.
    void shortGapsAreBridged()
    {
        Game g;
        g.core.pointerAt({740, 410});
        g.settle();
        g.clear();
        g.system(0);
        g.core.pointerAt({760, 420});
        g.core.flush(g.now += 600ms);
        QVERIFY(g.screen.take().isEmpty());
        QCOMPARE(g.rig->heard(), QStringList{"by 30,15"});
        g.system(1, QPoint(0, 0));
        QCOMPARE(g.screen.take(), QStringList{"shape 1"});
        g.system(0);
        g.core.flush(g.now += 700ms);
        QCOMPARE(g.screen.take(), (QStringList{"hide", "lock"}));
    }

    void mouseLookAtAKeyComesAtOnce()
    {
        Game alt; // a game that shows its pointer for as long as Alt is held
        alt.core.key(KEY_LEFTALT, 0, true, 0);
        alt.now += 5s;
        alt.core.key(KEY_LEFTALT, 0, false, 0);
        alt.clear();
        alt.system(0);
        alt.core.flush(alt.now += 50ms);
        QCOMPARE(alt.screen.take(), (QStringList{"hide", "lock"}));

        Game late; // the rig's word was sooner than the key
        late.clear();
        late.system(0);
        QVERIFY(late.screen.take().isEmpty());
        late.core.button(MouseButton::Right, true);
        QCOMPARE(late.screen.take(), (QStringList{"hide", "lock"}));
    }

    // A left click starts a launcher or mouse-look, and only the mouse tells which.
    void afterALeftClickMovementDecides()
    {
        const auto click = [](Game& g) {
            g.core.pointerAt({740, 410});
            g.core.button(MouseButton::Left, true);
            g.core.button(MouseButton::Left, false);
            g.now += 200ms;
            g.settle();
            g.clear();
            g.system(0);
        };
        Game look;
        click(look);
        look.core.pointerAt({750, 410});
        QVERIFY(look.screen.take().isEmpty());
        look.core.pointerAt({770, 410});
        QCOMPARE(look.screen.take(), (QStringList{"hide", "lock"}));
        look.settle();
        QCOMPARE(look.rig->heard(), QStringList{"by 45,0"}); // none of the movement is lost

        Game launcher;
        click(launcher);
        launcher.core.pointerAt({743, 411}); // a hand is never quite still
        launcher.core.flush(launcher.now += 600ms);
        launcher.system(1, QPoint(0, 0));
        QCOMPARE(launcher.screen.take(), QStringList{"shape 1"});

        Game old; // clicked long ago, so a launcher's gap is bridged while the mouse moves too
        click(old);
        old.system(1);
        old.now += 2s;
        old.clear();
        old.system(0);
        old.core.pointerAt({900, 500});
        old.core.flush(old.now += 600ms);
        QVERIFY(old.screen.take().isEmpty());

        Game early; // the rig's word was sooner than the click
        early.core.pointerAt({740, 410});
        early.settle();
        early.clear();
        early.system(0);
        early.core.button(MouseButton::Left, true);
        early.core.button(MouseButton::Left, false);
        early.core.pointerAt({770, 410});
        QCOMPARE(early.screen.take(), (QStringList{"hide", "lock"}));
    }

    void pointersGrowByWholeSteps()
    {
        const PointerImage image{QImage(10, 10, QImage::Format_ARGB32_Premultiplied), {3, 3}, 1};
        for (const auto& [ratio, size] : {std::pair{1.0, 10}, {1.25, 10}, {1.5, 20}, {2.0, 20}, {2.5, 20}, {3.0, 30}})
            QCOMPARE(fitToScreen(image, ratio).pixels.width(), size);
        QCOMPARE(fitToScreen(image, 2).hotspot, QPoint(6, 6));
    }

    void nativeRecordsMatchRecordedOnes()
    {
        auto rig = std::make_shared<Rig>();
        rig->way = InputLink::Route::Nvst;
        rig->now = 0x01861330;
        InputRecords records(rig);
        records.moveBy(24, 24);
        QCOMPARE(rig->commands[0].first, 0x0206);
        QCOMPARE(rig->commands[0].second.toHex(),
                 "000000240e0000000000000a07000000001800180000000000000000000000003013860100000000");
        records.key('A', ModShift, true);
        QCOMPARE(rig->commands[1].second.size(), 0x30);
        QVERIFY(rig->commands[1].second.toHex().startsWith("0000002c0e000000000000120300000000410001"));
        records.drawPointerInVideo(false);
        QCOMPARE(rig->commands[2].first, 0x0308);
        QCOMPARE(rig->commands[2].second.toHex(), "00");
    }

    void webRecords()
    {
        auto rig = std::make_shared<Rig>();
        rig->now = 5;
        InputRecords records(rig);
        records.moveBy(-1, 2);
        QCOMPARE(rig->sent[0].second.toHex(), "230000000000000005" "21" "0016" "07000000" "ffff0002" "0000" "00000000" "0000000000000005");
        records.button(MouseButton::Left, true);
        QCOMPARE(rig->sent[1].second.toHex(), "230000000000000005" "22" "08000000" "0100" "00000000" "0000000000000005");
        records.key('A', 0, true);
        QCOMPARE(rig->sent[2].second.toHex(), "230000000000000005" "22" "03000000" "0041" "0000" "0000" "0000000000000005");
        records.text("hé");
        QCOMPARE(rig->sent[3].second.toHex(), "22" "17000000" "68c3a9");
        QCOMPARE(rig->sent[0].first, InputLink::Lane::Ordered);
    }

    void positionsAreTheGamesOwnPixels()
    {
        Game g;
        g.clear();
        g.core.pointerAt({100 + 640, 50 + 360});
        g.settle();
        QCOMPARE(g.rig->heard(), QStringList{"at 960,540 of 1920x1080"});
        g.core.pointerAt({0, 9999}); // the black bars hold it at the edge
        g.settle();
        QCOMPARE(g.rig->heard(), QStringList{"at 0,1079 of 1920x1080"});
    }

    void movementIsAddedUpWithinAMillisecond()
    {
        Game g;
        g.mouseLook();
        g.settle();
        g.clear();
        g.core.pointerBy(1.5, 0);
        g.core.flush(g.now += 10ms);
        QCOMPARE(g.rig->heard(), QStringList{"by 1,0"});
        g.core.pointerBy(1, 1);
        const auto due = g.core.flush(g.now + 200us);
        QVERIFY(due);
        QCOMPARE(*due, g.now + 1ms);
        QVERIFY(g.rig->heard().isEmpty());
        g.core.pointerBy(1, 1);
        g.core.flush(*due);
        QCOMPARE(g.rig->heard(), QStringList{"by 2,2"}); // with the half left over from before
    }

    void mouseLookStartsAndEndsWithAButtonHeld()
    {
        Game g;
        g.core.pointerAt({740, 410});
        g.settle();
        g.clear();
        g.core.button(MouseButton::Right, true);
        QCOMPARE(g.rig->heard(), (QStringList{"at 960,540 of 1920x1080", "press 3"}));
        g.system(0);
        g.core.flush(g.now += 50ms);
        QCOMPARE(g.screen.take(), (QStringList{"hide", "lock"}));
        g.core.pointerBy(5, -3);
        g.settle();
        g.core.button(MouseButton::Right, false);
        QCOMPARE(g.rig->heard(), (QStringList{"by 5,-3", "release 3"}));
        g.system(1, QPoint(32768, 32768));
        const auto did = g.screen.take();
        QVERIFY(did[0].startsWith("unlock 740.0"));
        QCOMPARE(did[1], "shape 1");
    }

    void menuLetsGoOfEverything()
    {
        Game g;
        g.mouseLook();
        g.clear();
        g.core.key(KEY_LEFTSHIFT, 0, true, 0);
        g.core.key(KEY_W, 'W', true, 0);
        g.core.button(MouseButton::Left, true);
        QCOMPARE(g.rig->heard(), (QStringList{"down a0 mod 0", "down 57 mod 1", "press 1"}));
        g.core.setMenuOpen(true);
        QCOMPARE(g.rig->heard(), (QStringList{"up 57 mod 1", "up a0 mod 0", "release 1"}));
        QCOMPARE(g.screen.take(), (QStringList{"unlock", "release"}));
        g.core.key(KEY_W, 'W', false, 0);
        g.core.pointerBy(9, 9);
        g.settle();
        QVERIFY(g.rig->heard().isEmpty());
        g.core.setMenuOpen(false); // Shift never came up
        QCOMPARE(g.rig->heard(), (QStringList{"locks 70", "down a0 mod 0"}));
        QCOMPARE(g.screen.take(), (QStringList{"hide", "lock"}));
    }

    void releasesWaitForRoom()
    {
        Game g;
        g.mouseLook();
        g.core.key(KEY_LEFTSHIFT, 0, true, 0);
        g.core.key(KEY_W, 'W', true, 0);
        g.core.button(MouseButton::Left, true);
        g.clear();
        g.rig->full = true;
        g.core.key(KEY_W, 'W', false, 0);
        g.core.button(MouseButton::Left, false);
        g.core.setMenuOpen(true);
        const auto wake = g.core.flush(g.now);
        QVERIFY(wake);
        g.rig->full = false;
        g.core.flush(*wake);
        QCOMPARE(g.rig->heard(), (QStringList{"up 57 mod 1", "release 1", "up a0 mod 0"}));
    }

    void pressedAgainBeforeTheReleaseWentThrough()
    {
        Game g(InputLink::Route::Nvst);
        g.core.key(KEY_W, 'W', true, 0);
        g.clear();
        g.rig->full = true;
        g.core.key(KEY_W, 'W', false, 0);
        g.core.key(KEY_W, 'W', true, 0);
        g.rig->full = false;
        g.settle();
        QCOMPARE(g.rig->commands.size(), 2u);
        QCOMPARE(int(g.rig->commands[0].second[12]), 4);
        QCOMPARE(int(g.rig->commands[1].second[12]), 3);
    }

    void releasesStayWithTheirRig()
    {
        Game g;
        g.core.button(MouseButton::Right, true);
        g.rig->full = true;
        g.core.setMenuOpen(true);
        auto next = std::make_shared<Rig>();
        g.core.setLink(next);
        g.settle();
        QVERIFY(next->heard().isEmpty());
    }

    void shortcuts()
    {
        Game g;
        g.clear();
        g.core.key(KEY_LEFTCTRL, 0, true, 0);
        g.core.key(KEY_G, 'G', true, 0);
        g.core.key(KEY_G, 'G', false, 0);
        QCOMPARE(g.actions, std::vector{StreamAction::Menu});
        QCOMPARE(g.rig->heard(), QStringList{"down a2 mod 0"});
        g.core.key(KEY_V, 'V', true, 0); // nothing to paste, so it is the game's
        QCOMPARE(g.rig->heard(), QStringList{"down 56 mod 2"});
        g.core.key(KEY_V, 'V', false, 0);
        g.core.setCanPaste(true);
        g.core.key(KEY_V, 'V', true, 0);
        QCOMPARE(g.actions.back(), StreamAction::Paste);
        g.core.key(KEY_LEFTSHIFT, 0, true, 0);
        g.rig->heard();
        g.core.key(KEY_N, 'N', true, 0); // Ctrl+Shift+N is not Ctrl+N
        QCOMPARE(g.rig->heard(), QStringList{"down 4e mod 3"});
    }

    void lettersGoByPlaceAndShortcutsByLetter()
    {
        Game g;
        g.clear();
        g.core.key(KEY_Q, 'A', true, 0); // AZERTY
        QCOMPARE(g.rig->heard(), QStringList{"down 51 mod 0"});
        g.core.key(KEY_LEFTCTRL, 0, true, 0);
        g.core.key(KEY_SEMICOLON, 'M', true, 0);
        QCOMPARE(g.actions, std::vector{StreamAction::Microphone});
    }

#ifndef Q_OS_WIN
    void layoutsHaveGeForceNowsNames()
    {
        for (const auto& [name, tag] : {std::pair{"French", "fr-FR"}, {"French (BEPO)", "fr-FR"}, {"French (US)", "en-US"},
                                        {"French (Switzerland)", "fr-CH"}, {"German (Switzerland)", "de-CH"},
                                        {"Norwegian", "nb-NO"}, {"Japanese", "ja-106"}, {"English (Dvorak)", "en-US"},
                                        {"English (UK)", "en-GB"}, {"Spanish", "es-ES_tradnl"}, {"", "en-US"}})
            QCOMPARE(gfnKeyboardLayout(QString(name)), tag);
    }
#endif

    void windowsLocalesBecomeGeForceNowsNames()
    {
        for (const auto& [locale, tag] : {std::pair<const char*, const char*>
                 {"de-DE", "de-DE"}, {"de-CH", "de-CH"}, {"de-LU", "de-DE"}, {"es-ES", "es-ES_tradnl"}, {"es-AR", "es-MX"},
                 {"ja-JP", "ja-106"}, {"en-GB", "en-GB"}, {"en-NZ", "en-US"}, {"fr-CA", "fr-CA"}, {"nl-BE", "nl-BE"},
                 {"nl-NL", "nl-NL"}, {"cy-GB", "cy-GB"}, {"iu-Latn-CA", "iu-Latn-CA"}, {"zh-HK", "zh-HK"}, {"zh-TW", "zh-TW"}, {"", "en-US"}})
            QCOMPARE(QString::fromUtf8(gfnKeyboardLayoutFor(locale)), QString(tag));
    }

    void windowsScanCodesBecomePlaces()
    {
        QCOMPARE(linuxFromScan(0x11, false), KEY_W);
        QCOMPARE(linuxFromScan(0x1c, false), KEY_ENTER);
        QCOMPARE(linuxFromScan(0x1c, true), KEY_KPENTER);
        QCOMPARE(linuxFromScan(0x1d, true), KEY_RIGHTCTRL);
        QCOMPARE(linuxFromScan(0x38, true), KEY_RIGHTALT);
        QCOMPARE(linuxFromScan(0x47, false), KEY_KP7);
        QCOMPARE(linuxFromScan(0x47, true), KEY_HOME);
        QCOMPARE(linuxFromScan(0x53, true), KEY_DELETE);
        QCOMPARE(linuxFromScan(0x5b, true), KEY_LEFTMETA);
        QCOMPARE(linuxFromScan(0x7f, false), 0u);
    }

    void nativeRigStopsDrawingItsPointer()
    {
        Game g(InputLink::Route::Nvst);
        QCOMPARE(g.screen.take().last(), "hide"); // the video has one, and two would be wrong
        g.rig->commands.clear();
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(1)));
        g.settle();
        QCOMPARE(g.rig->commands[0].first, 0x0308);
        QCOMPARE(g.rig->commands[0].second.toHex(), "00");
        QCOMPARE(g.screen.take().last(), "shape 1");

        g.rig->commands.clear();
        g.core.cursorMessage(InputLink::CursorSource::BitmapCommand, span(QByteArray(90, 'z')));
        g.settle();
        QCOMPARE(g.unknown, 1);
        QCOMPARE(g.rig->commands[0].second.toHex(), "03");
        QCOMPARE(g.screen.take().last(), "hide");
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(12)));
        g.settle();
        QCOMPARE(g.screen.take().last(), "shape 12");
    }

    // Later messages only name the image that could not be read, so the rig goes on drawing it.
    void unreadablePointerStaysInTheVideo()
    {
        Game g(InputLink::Route::Nvst);
        const auto send = [&](InputLink::CursorSource source, const QByteArray& m) { g.core.cursorMessage(source, span(m)); g.settle(); };
        const auto inVideo = [&] { return g.rig->commands.back().second.toHex(); };
        send(InputLink::CursorSource::SystemCommand, u32(0));
        QVERIFY(g.core.relative());
        QCOMPARE(inVideo(), "00");
        send(InputLink::CursorSource::BitmapCommand, bitmapMessage(9, {}, "not an image", QByteArray::fromHex("a349d472016400")));
        QCOMPARE(g.unknown, 1);
        QVERIFY(!g.core.relative()); // it has a place, so mouse-look is over all the same
        QCOMPARE(inVideo(), "03");
        QCOMPARE(g.screen.take().last(), "hide");
        send(InputLink::CursorSource::SystemCommand, u32(1));
        QCOMPARE(inVideo(), "00");
        QCOMPARE(g.screen.take().last(), "shape 1");
        send(InputLink::CursorSource::BitmapCommand, QByteArray::fromHex("090000000000a349d47200"));
        QCOMPARE(inVideo(), "03");
        QCOMPARE(g.screen.take().last(), "hide");
        QCOMPARE(g.unknown, 1);
    }

    // From the first word about the pointer on, it is ours to show.
    void hiddenTakesThePointerOutOfTheVideo()
    {
        Game g(InputLink::Route::Nvst);
        g.rig->commands.clear();
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(0)));
        g.settle();
        QVERIFY(g.core.relative());
        QCOMPARE(g.rig->commands.back().first, 0x0308);
        QCOMPARE(g.rig->commands.back().second.toHex(), "00");
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(1)));
        g.settle();
        QCOMPARE(g.screen.take().last(), "shape 1");
    }

    void whatCountsAsAPointer()
    {
        using S = InputLink::CursorSource;
        CursorInbox box;
        box.take(S::SystemCommand, span(u32(0)));
        box.take(S::Channel, span(QByteArray(7, '\0')));
        QVERIFY(!box.seen());
        box.take(S::SystemCommand, span(u32(1) + QByteArray("\x0c\x80\x16\x80", 4))); // as NVIDIA's app was told
        QVERIFY(box.seen());
        CursorInbox other;
        other.take(S::Channel, span(QByteArray("\0\1\0\0\0\0\0", 7)));
        QVERIFY(other.seen());
    }

    void bitmapsDuringMouseLookDoNotEndIt()
    {
        Game g(InputLink::Route::Nvst);
        const auto bitmap = [&](const QByteArray& m) { g.core.cursorMessage(InputLink::CursorSource::BitmapCommand, span(m)); g.settle(); };
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(0)));
        g.settle();
        QImage image(24, 24, QImage::Format_ARGB32);
        image.fill(Qt::red);
        bitmap(bitmapMessage(1000, {5, 6}, bmp(image), QByteArray::fromHex("016400")));
        QVERIFY(g.core.relative());
        bitmap(QByteArray::fromHex("e80300000000"));
        QVERIFY(g.core.relative());
        bitmap(QByteArray(90, 'z'));
        QVERIFY(g.core.relative());
        bitmap(QByteArray::fromHex("e80300000000a349d47200")); // with a place it is back, and the image was kept
        QVERIFY(!g.core.relative());
        QCOMPARE(g.screen.take().last(), "image");
        QCOMPARE(g.screen.image.hotspot, QPoint(5, 6));
    }

    // NVIDIA's app was once told of a pointer whose image it had never been sent.
    void unknownBitmapIsAnArrow()
    {
        Game g(InputLink::Route::Nvst);
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(0)));
        g.settle();
        g.core.cursorMessage(InputLink::CursorSource::BitmapCommand, span(QByteArray::fromHex("e80300000000ff7fff7f01")));
        g.settle();
        QVERIFY(!g.core.relative());
        QCOMPARE(g.screen.take().last(), "shape 1");
    }
};

QTEST_GUILESS_MAIN(InputTest)
#include "input_test.moc"
