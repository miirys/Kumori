// A window with a pretend rig behind it, for trying the pointer without a stream.
//
// What the rig would hear is printed as hex, one record a line. Lines on standard input play the
// game: "shape 0" hides the pointer, "shape 1 50 50" brings the arrow back at half the width and
// height, "image FILE X Y" shows a picture with its hotspot, "menu 1" and "menu 0" open and close
// the menu, "full 1" and "full 0" switch full screen, "grab 1" takes the desktop's shortcuts,
// "stall 500" holds the interface up for half a second, "layout" prints the keyboard layout.

#include "input/KeyboardLayout.h"
#include "input/StreamInput.h"

#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QQuickWindow>
#include <QSocketNotifier>
#include <QThread>
#include <QTimer>

#include <chrono>
#include <cstdio>
#include <mutex>
#include <unistd.h>

using namespace kumori;

namespace {

class PretendRig : public InputLink {
public:
    Route route() const override { return Route::WebRtc; }
    int protocolVersion() const override { return 2; }
    std::uint64_t clockMicros() const override
    {
        using namespace std::chrono;
        return std::uint64_t(duration_cast<microseconds>(steady_clock::now().time_since_epoch()).count());
    }
    bool send(Lane, std::span<const std::uint8_t> m) override
    {
        const QByteArray hex = QByteArray(reinterpret_cast<const char*>(m.data()), qsizetype(m.size())).toHex();
        std::printf("rig %s\n", hex.constData());
        return true;
    }
    bool sendCommand(Lane, std::uint16_t, std::span<const std::uint8_t>) override { return false; }
    void onCursor(CursorHandler handler) override
    {
        const std::lock_guard hold(m_lock);
        m_handler = std::move(handler);
    }
    void say(const QByteArray& m)
    {
        const std::lock_guard hold(m_lock);
        if (m_handler)
            m_handler(CursorSource::Channel, {reinterpret_cast<const std::uint8_t*>(m.constData()), std::size_t(m.size())});
    }

private:
    std::mutex m_lock;
    CursorHandler m_handler;
};

// Says which keys and clicks reach the interface. None may while the game has them.
class Window : public QQuickWindow {
    void keyPressEvent(QKeyEvent* e) override { std::printf("window key %x\n", unsigned(e->key())); }
    void mousePressEvent(QMouseEvent*) override { std::printf("window press\n"); }
};

QByteArray u16(int v) { return QByteArray(1, char(v)) + char(v >> 8); }

QByteArray message(bool custom, int id, int x, int y, const QByteArray& file, const QList<QByteArray>& at)
{
    const QByteArray text = file.toBase64();
    QByteArray m;
    m.append(char(custom)).append(char(id)).append(char(x)).append(char(y)).append(char(9)).append("image/png");
    m += u16(int(text.size())) + text;
    if (at.size() == 2)
        m += u16(int(at[0].toDouble() * 655.35)) + u16(int(at[1].toDouble() * 655.35));
    return m;
}

} // namespace

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    Window window;
    window.setTitle("Pointer lab");
    window.setColor(QColor(40, 44, 60));
    window.resize(1280, 720);

    auto rig = std::make_shared<PretendRig>();
    StreamInput input;
    input.attach(&window);
    const auto place = [&] {
        const QSizeF fitted = QSizeF(1920, 1080).scaled(window.size(), Qt::KeepAspectRatio);
        input.setPicture({QPointF((window.width() - fitted.width()) / 2, (window.height() - fitted.height()) / 2), fitted},
                         {1920, 1080});
    };
    QObject::connect(&window, &QWindow::widthChanged, &input, place);
    QObject::connect(&window, &QWindow::heightChanged, &input, place);
    QObject::connect(&input, &StreamInput::shortcut, &input, [&](StreamInput::Shortcut which) {
        std::printf("shortcut %d\n", int(which));
        if (which == StreamInput::Shortcut::Menu)
            input.setMenuOpen(true);
    });
    QObject::connect(&input, &StreamInput::relativeChanged, &input, [](bool on) { std::printf("relative %d\n", on); });
    place();
    input.setLink(rig);
    window.show();

    // Frames keep coming, as they do from a rig.
    QTimer video;
    QObject::connect(&video, &QTimer::timeout, &window, [&, blue = 60]() mutable {
        blue ^= 1;
        window.setColor(QColor(40, 44, blue));
    });
    video.start(16);

    int images = 0;
    QSocketNotifier commands(STDIN_FILENO, QSocketNotifier::Read);
    QObject::connect(&commands, &QSocketNotifier::activated, &input, [&] {
        char buffer[4096];
        const auto n = read(STDIN_FILENO, buffer, sizeof buffer);
        if (n <= 0) {
            app.quit();
            return;
        }
        for (const QByteArray& line : QByteArray(buffer, n).split('\n')) {
            const auto words = line.simplified().split(' ');
            if (words[0] == "shape" && words.size() > 1) {
                rig->say(message(false, words[1].toInt(), 0, 0, {}, words.mid(2)));
            } else if (words[0] == "image" && words.size() > 3) {
                QFile file(QString::fromLocal8Bit(words[1]));
                if (file.open(QIODevice::ReadOnly))
                    rig->say(message(true, ++images, words[2].toInt(), words[3].toInt(), file.readAll(), words.mid(4)));
            } else if (words[0] == "menu" && words.size() > 1) {
                input.setMenuOpen(words[1] == "1");
            } else if (words[0] == "grab" && words.size() > 1) {
                input.setKeyboardGrab(words[1] == "1");
            } else if (words[0] == "layout") {
                QElapsedTimer took;
                took.start();
                const QByteArray tag = keyboardLayout().toLatin1();
                std::printf("layout %s in %lld ms\n", tag.constData(), static_cast<long long>(took.elapsed()));
            } else if (words[0] == "stall" && words.size() > 1) {
                QThread::msleep(words[1].toULong());
            } else if (words[0] == "full" && words.size() > 1) {
                window.setVisibility(words[1] == "1" ? QWindow::FullScreen : QWindow::Windowed);
            }
        }
    });
    return app.exec();
}
