#include "stream/nvst/PointerAsk.h"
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
    std::uint64_t now = 0;
    std::vector<std::pair<Lane, QByteArray>> sent;
    std::vector<std::pair<std::uint16_t, QByteArray>> commands;
    std::vector<Lane> lanes; // of the commands

    Route route() const override { return way; }
    int protocolVersion() const override { return version; }
    std::uint64_t clockMicros() const override { return now; }
    bool send(Lane lane, std::span<const std::uint8_t> m) override
    {
        sent.emplace_back(lane, QByteArray(reinterpret_cast<const char*>(m.data()), qsizetype(m.size())));
        return true;
    }
    bool sendCommand(Lane lane, std::uint16_t code, std::span<const std::uint8_t> p) override
    {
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

std::span<const std::uint8_t> span(const QByteArray& b)
{
    return {reinterpret_cast<const std::uint8_t*>(b.constData()), std::size_t(b.size())};
}

struct Game {
    Screen screen;
    std::shared_ptr<Rig> rig = std::make_shared<Rig>();
    std::vector<StreamAction> actions;
    int unknown = 0;
    InputCore core{screen, {.action = [this](StreamAction a, std::uint32_t) { actions.push_back(a); },
                            .activeChanged = [](bool) {},
                            .relativeChanged = [](bool) {},
                            .activity = [] {},
                            .unknownPointer = [this](auto) { ++unknown; }},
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
};

} // namespace

class InputTest : public QObject {
    Q_OBJECT

private slots:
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

    void bitmapCursorNeedsEveryByte()
    {
        const QByteArray file = png(24);
        const QByteArray good = u32(9) + u32(quint32(file.size())) + u32(24) + u32(24) + u32(5) + u32(6) + file;
        const auto m = readBitmapCursor(span(good));
        QVERIFY(m && m->image);
        QCOMPARE(m->image->hotspot, QPoint(5, 6));
        QVERIFY(!m->endsMouseLook);
        QVERIFY(!readBitmapCursor(span(good + "x")));
        QVERIFY(!readBitmapCursor(span(good.chopped(1))));
        QVERIFY(!readBitmapCursor(span(QByteArray(200, 'q'))));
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
        QCOMPARE(g.rig->lanes.back(), InputLink::Lane::Unordered);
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
        QCOMPARE(look.screen.take(), (QStringList{"hide", "lock"}));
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
        g.system(0);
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
        g.system(0);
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
        QCOMPARE(g.rig->commands[0].second.toHex(), "01");
        QCOMPARE(g.screen.take().last(), "hide");
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(12)));
        g.settle();
        QCOMPARE(g.screen.take().last(), "shape 12");
    }

    // As a real rig did: a command that hides the pointer, and the game's own one on the channel.
    void nativeRigSpeaksOnTheChannel()
    {
        Game g(InputLink::Route::Nvst);
        const auto channel = [&](const QByteArray& m) { g.core.cursorMessage(InputLink::CursorSource::Channel, span(m)); g.settle(); };
        const auto command = [&](InputLink::CursorSource source, const QByteArray& m) { g.core.cursorMessage(source, span(m)); g.settle(); };
        command(InputLink::CursorSource::SystemCommand, u32(0));
        QVERIFY(g.core.relative());
        channel(channelMessage(true, 7, {3, 4}, png(24)));
        QVERIFY(!g.core.relative());
        QCOMPARE(g.screen.take().last(), "image");
        command(InputLink::CursorSource::BitmapCommand, QByteArray(90, 'z'));
        QCOMPARE(g.unknown, 0);
        QCOMPARE(g.rig->commands.back().second.toHex(), "00"); // still not in the video
        // Only images so far, so hiding is still left to the command.
        command(InputLink::CursorSource::SystemCommand, u32(0));
        QVERIFY(g.core.relative());
        channel(channelMessage(false, 1, {}, {}));
        QCOMPARE(g.screen.take().last(), "shape 1");
        command(InputLink::CursorSource::SystemCommand, u32(0));
        QVERIFY(!g.core.relative());
        channel(channelMessage(false, 0, {}, {}));
        QVERIFY(g.core.relative());
    }

    // A real rig said "hidden" as the stream began and then nothing.
    void hiddenLeavesThePointerInTheVideo()
    {
        Game g(InputLink::Route::Nvst);
        g.rig->commands.clear();
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(0)));
        g.settle();
        QVERIFY(g.core.relative());
        for (const auto& c : g.rig->commands) QVERIFY(c.first != 0x0308);
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(1)));
        g.settle();
        QCOMPARE(g.rig->commands.back().first, 0x0308);
        QCOMPARE(g.rig->commands.back().second.toHex(), "00");
        QCOMPARE(g.screen.take().last(), "shape 1");
    }

    void askingForThePointer()
    {
        using namespace std::chrono_literals;
        using A = PointerAsk;
        const auto System = InputLink::CursorSource::SystemCommand;
        struct Try {
            std::vector<A::Way> asked;
            std::vector<bool> drawn;
            A::Clock::time_point now{1h};
            A ask{{[this](A::Way w) { asked.push_back(w); }, [this](bool on) { drawn.push_back(on); }, [](const std::string&) {}}};
            void run(std::chrono::milliseconds time) { for (const auto end = now + time; now < end; now += 5ms) ask.tick(now); }
        };
        const auto hidden = u32(0), arrow = u32(1);
        {
            // Shown before the first picture: nothing to do.
            Try t;
            t.ask.told(System, span(arrow), t.now);
            t.ask.begin(t.now);
            t.ask.setInVideo(false);
            t.run(60s);
            QVERIFY(t.asked.empty());
            QCOMPARE(t.drawn, (std::vector<bool>{false, false})); // told again, in case it missed it
        }
        {
            // A rig that never says more. Each way gets its turn, then it is left alone.
            Try t;
            t.ask.told(System, span(hidden), t.now);
            t.ask.begin(t.now);
            t.run(17s);
            QCOMPARE(t.asked, (std::vector<A::Way>{A::Again, A::OffAndOn, A::Window, A::Outside, A::Middle}));
            t.run(200s);
            QCOMPARE(t.asked.size(), 5u + 4u + 4u);
            QCOMPARE(t.drawn.back(), true);
        }
        {
            // The second way works, and the rig answers only when it is asked.
            Try t;
            t.ask.begin(t.now);
            t.run(4600ms);
            QCOMPARE(t.asked.back(), A::OffAndOn);
            t.ask.told(System, span(arrow), t.now);
            t.run(10s);
            QVERIFY(t.asked.size() >= 11);
            QCOMPARE(t.asked.back(), A::OffAndOn);
            // Then it speaks up by itself, so asking stops.
            t.run(500ms);
            const auto last = t.asked.size();
            t.now += 450ms;
            t.ask.told(System, span(hidden), t.now);
            t.run(10s);
            QVERIFY(t.asked.size() <= last + 1);
        }
    }

    void bitmapsDuringMouseLookDoNotEndIt()
    {
        Game g(InputLink::Route::Nvst);
        g.core.cursorMessage(InputLink::CursorSource::SystemCommand, span(u32(0)));
        g.settle();
        const QByteArray file = png(24);
        g.core.cursorMessage(InputLink::CursorSource::BitmapCommand,
                             span(u32(9) + u32(quint32(file.size())) + u32(24) + u32(24) + u32(5) + u32(6) + file));
        QVERIFY(g.core.relative());
        g.core.cursorMessage(InputLink::CursorSource::BitmapCommand, span(QByteArray(90, 'z')));
        QVERIFY(g.core.relative());
    }
};

QTEST_GUILESS_MAIN(InputTest)
#include "input_test.moc"
