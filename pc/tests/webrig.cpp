// The browser route's counterpart to rig.cpp: a pretend rig made with libdatachannel, and the real
// engine against it.
//
//   webrig CLIP.h264 [seconds] [lost in a thousand]
//   webrig --serve CLIP.h264 FOLDER      the rig alone, for start_test

#include "pretend.h"
#include "stream/Bytes.h"
#include "stream/Engine.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"

#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslKey>
#include <QTemporaryDir>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>

#include <rtc/rtc.hpp>

#include <map>
#include <mutex>
#include <thread>

using namespace kumori;
using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

struct WebRig {
    std::vector<QByteArray> pictures;
    int lossPerThousand = 0;
    std::shared_ptr<rtc::PeerConnection> pc;
    std::shared_ptr<rtc::Track> video, audio;
    std::shared_ptr<rtc::DataChannel> control;
    std::vector<std::shared_ptr<rtc::DataChannel>> theirs;
    std::thread sender;
    std::atomic<bool> quit{false};
    std::atomic<int> naks{0}, resent{0}, keys{0}, reports{0}, inputs{0}, arrivals{0};
    std::mutex lock;
    std::map<std::uint16_t, Bytes> sent;
    std::uint16_t resendSequence = 0;

    static rtc::binary wire(View v) { return {reinterpret_cast<const std::byte*>(v.data()), reinterpret_cast<const std::byte*>(v.data()) + v.size()}; }

    void rtcp(View v)
    {
        while (v.size() >= 8) {
            const int kind = v[0] & 31, type = v[1];
            const std::size_t size = std::min<std::size_t>(v.size(), ((v[2] << 8 | v[3]) + 1) * 4u);
            if (type == 206 && kind == 1) ++keys;
            else if (type == 205 && kind == 15) ++arrivals;
            else if (type == 201) ++reports;
            else if (type == 205 && kind == 1) {
                ++naks;
                for (std::size_t i = 12; i + 4 <= size; i += 4) {
                    const std::uint16_t first = std::uint16_t(v[i] << 8 | v[i + 1]), mask = std::uint16_t(v[i + 2] << 8 | v[i + 3]);
                    again(first);
                    for (int b = 0; b < 16; ++b) if (mask >> b & 1) again(std::uint16_t(first + b + 1));
                }
            }
            v = v.subspan(size);
        }
    }
    void again(std::uint16_t s)
    {
        std::scoped_lock hold(lock);
        const auto it = sent.find(s);
        if (it == sent.end()) return;
        const View old = it->second;
        Writer w(old.size() + 2);
        w.u8(old[0]).u8(std::uint8_t((old[1] & 0x80) | 97)).be(resendSequence++).bytes(old.subspan(4, 4)).be(std::uint32_t(2)).be(s).bytes(old.subspan(12));
        ++resent;
        video->send(wire(w));
    }

    void send()
    {
        std::uint16_t sequence = 65100, soundSequence = 0;
        unsigned dice = 7;
        std::uint32_t stamp = 0xffff0000u;
        auto due = std::chrono::steady_clock::now();
        for (std::size_t n = 0; !quit; ++n) {
            std::this_thread::sleep_until(due += 16667us);
            const QByteArray& p = pictures[n % pictures.size()];
            // The parts between start codes, those too long for one packet cut up (RFC 6184).
            std::vector<QByteArray> packets;
            for (qsizetype at = p.indexOf(QByteArray("\0\0\1", 3)); at >= 0;) {
                at += 3;
                auto next = p.indexOf(QByteArray("\0\0\1", 3), at);
                QByteArray unit = p.mid(at, next < 0 ? -1 : next - at);
                while (unit.endsWith('\0')) unit.chop(1);
                at = next;
                if (unit.size() <= 1100) {
                    packets.push_back(unit);
                    continue;
                }
                for (qsizetype i = 1; i < unit.size(); i += 1100) {
                    const bool first = i == 1, last = i + 1100 >= unit.size();
                    packets.push_back(QByteArray(1, char((unit[0] & 0xe0) | 28)) + char((first ? 0x80 : 0) | (last ? 0x40 : 0) | (unit[0] & 0x1f)) + unit.mid(i, 1100));
                }
            }
            for (std::size_t i = 0; i < packets.size(); ++i) {
                Writer w(1200);
                w.u8(0x80).u8(std::uint8_t(96 | (i + 1 == packets.size() ? 0x80 : 0))).be(sequence).be(stamp).be(std::uint32_t(1));
                w.bytes({reinterpret_cast<const std::uint8_t*>(packets[i].constData()), std::size_t(packets[i].size())});
                const rtc::binary b = wire(w);
                {
                    std::scoped_lock hold(lock);
                    sent[sequence++] = w.take();
                    if (sent.size() > 3000) sent.erase(sent.begin());
                }
                dice = dice * 1103515245 + 12345;
                if (int(dice >> 8 & 0x3ff) >= lossPerThousand && video->isOpen()) video->send(b);
            }
            // Three packets of silence for two pictures would be right; two each are enough here.
            for (int i = 0; i < 2 && audio->isOpen(); ++i) {
                Writer w(16);
                w.u8(0x80).u8(111).be(soundSequence).be(std::uint32_t(soundSequence) * 480).be(std::uint32_t(3)).u8(0xf4).u8(0xff).u8(0xfe);
                ++soundSequence;
                audio->send(wire(w));
            }
            stamp += 1500;
        }
    }

    void meet(QWebSocket* s)
    {
        rtc::Configuration c;
        c.disableAutoNegotiation = true;
        pc = std::make_shared<rtc::PeerConnection>(c);
        rtc::Description::Video v("video", rtc::Description::Direction::SendOnly);
        v.addH264Codec(96);
        v.addRtxCodec(97, 96, 90000);
        v.addSSRC(1, "rig");
        v.addSSRC(2, "rig");
        video = pc->addTrack(v);
        video->onMessage([this](rtc::binary b) { rtcp({reinterpret_cast<const std::uint8_t*>(b.data()), b.size()}); }, nullptr);
        rtc::Description::Audio a("audio", rtc::Description::Direction::SendOnly);
        a.addOpusCodec(111);
        a.addSSRC(3, "rig");
        audio = pc->addTrack(a);
        control = pc->createDataChannel("control_channel");
        control->onOpen([this] { control->send(std::string("{\"timerNotification\":{\"secondsLeft\":300}}")); });
        pc->onDataChannel([this](std::shared_ptr<rtc::DataChannel> d) {
            fprintf(stderr, "rig: channel %s, %s\n", d->label().c_str(), d->reliability().unordered ? "newest wins" : "in order");
            theirs.push_back(d);
            const std::weak_ptr weak = d;
            d->onMessage([this](rtc::message_variant) { ++inputs; });
            if (d->label() == "cursor_channel" && qgetenv("POINTER") != "hidden") d->send(wire(Bytes{0, 1, 0, 0, 0, 0, 0})); // the arrow
            if (d->label() == "input_channel_v1") d->send(wire(Writer().le(std::uint16_t(526)).le(std::uint16_t(3))));
        });
        pc->onStateChange([this](rtc::PeerConnection::State st) {
            if (st == rtc::PeerConnection::State::Connected && !sender.joinable()) sender = std::thread([this] { send(); });
        });
        pc->onGatheringStateChange([this, s](rtc::PeerConnection::GatheringState g) {
            if (g != rtc::PeerConnection::GatheringState::Complete) return;
            QMetaObject::invokeMethod(s, [this, s] {
                const QJsonObject offer{{u"type"_s, u"offer"_s}, {u"sdp"_s, QString::fromStdString(std::string(*pc->localDescription()))},
                                        {u"nvstServerOverrides"_s, u"video[0].adaptiveQuantization.spatialAQSetting:7\r\n"_s}};
                const QJsonObject m{{u"ackid"_s, 2}, {u"peer_msg"_s, QJsonObject{{u"from"_s, 1}, {u"to"_s, 2}, {u"msg"_s, QString::fromUtf8(QJsonDocument(offer).toJson())}}}};
                s->sendTextMessage(QString::fromUtf8(QJsonDocument(m).toJson()));
            });
        });
        QObject::connect(s, &QWebSocket::textMessageReceived, [this, s](const QString& t) {
            const auto o = QJsonDocument::fromJson(t.toUtf8()).object();
            if (const auto info = o[u"peer_info"_s].toObject(); !info.isEmpty() && info[u"id"_s].toInt() != 2)
                s->sendTextMessage(u"{\"ackid\":1,\"peer_info\":{\"name\":\"%1\",\"id\":2}}"_s.arg(info[u"name"_s].toString()));
            const auto m = QJsonDocument::fromJson(o[u"peer_msg"_s].toObject()[u"msg"_s].toString().toUtf8()).object();
            if (m[u"type"_s].toString() == u"answer") {
                fprintf(stderr, "rig: answer, %d bytes and %d of settings\n", int(m[u"sdp"_s].toString().size()), int(m[u"nvstSdp"_s].toString().size()));
                fprintf(stderr, "rig: what it insists on is %s\n", m[u"nvstSdp"_s].toString().contains(u"\na=video.adaptiveQuantization.spatialAQSetting:7\n") ? "there" : "missing");
                pc->setRemoteDescription(rtc::Description(m[u"sdp"_s].toString().toStdString(), "answer"));
            }
        });
        pc->setLocalDescription(rtc::Description::Type::Offer);
    }
};

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    auto args = app.arguments();
    const bool alone = args.value(1) == u"--serve" && args.size() == 4;
    const QString folder = alone ? args.takeLast() : QString();
    if (alone) args.removeAt(1);
    if (args.size() < 2) return 2;
    QFile f(args[1]);
    if (!f.open(QIODevice::ReadOnly)) return 2;
    WebRig rig;
    rig.pictures = picturesOf(f.readAll());
    rig.lossPerThousand = args.value(3, u"0"_s).toInt();

    QTemporaryDir dir;
    if (!alone) trustIdentity(dir.path());
    const QString where = alone ? folder : dir.path();
    QWebSocketServer server(u"rig"_s, QWebSocketServer::SecureMode);
    QFile c(where + u"/cert.pem"_s), k(where + u"/key.pem"_s);
    if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly)) return 2;
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setLocalCertificate(QSslCertificate(&c));
    tls.setPrivateKey(QSslKey(&k, QSsl::Ec));
    tls.setPeerVerifyMode(QSslSocket::VerifyNone);
    server.setSslConfiguration(tls);
    server.listen(QHostAddress::LocalHost);
    QObject::connect(&server, &QWebSocketServer::newConnection, [&] {
        auto* s = server.nextPendingConnection();
        fprintf(stderr, "rig: signed in at %s\n", qPrintable(s->requestUrl().path()));
        rig.meet(s);
    });
    if (alone) {
        printf("%d\n", int(server.serverPort()));
        fflush(stdout);
        return app.exec();
    }

    hardware::describe({.name = u"none"_s, .software = true});
    hardware::look();
    EngineConfig config;
    config.session.id = u"session-1"_s;
    config.session.signalingUrl = u"wss://127.0.0.1:%1/nvst"_s.arg(server.serverPort());
    config.session.serverHost = u"127.0.0.1"_s;
    config.session.ice = {IceServer{{u"stun:127.0.0.1:9"_s}, {}, {}}}; // nobody there, and nobody outside is asked
    config.mode = {1280, 720, 60};
    config.muted = true;
    config.feed = std::make_shared<PictureFeed>();
    int shown = 0, left = 0;
    bool ready = false;
    auto* e = StreamEngine::make(config, &app);
    QObject::connect(e, &StreamEngine::progress, [](const QString& s) { fprintf(stderr, "player: %s\n", qPrintable(s)); });
    QObject::connect(e, &StreamEngine::inputReady, [&] { ready = true; });
    QObject::connect(e, &StreamEngine::timeWarning, [&](int s) { left = s; });
    QObject::connect(e, &StreamEngine::stopped, [](const QString& w, const QString& d) { fprintf(stderr, "player: stopped: %s (%s)\n", qPrintable(w), qPrintable(d)); });
    QTimer draw, mouse;
    QObject::connect(&draw, &QTimer::timeout, [&] {
        bool more = false;
        if (config.feed->take(more)) config.feed->shown(), ++shown;
    });
    draw.start(5);
    QObject::connect(&mouse, &QTimer::timeout, [&] { if (e->input()->protocolVersion()) e->input()->send(InputLink::Lane::Unordered, Bytes(24)); });
    mouse.start(10);
    e->start();
    QTimer::singleShot(args.value(2, u"5"_s).toInt() * 1000, [&] {
        const auto s = e->stats();
        fprintf(stderr, "player: %lld decoded, %d shown, %lld packets, %lld lost, rtt %.2f ms, jitter %.2f ms, input %s, time left %d\n", s.framesDecoded, shown, s.packetsReceived, s.packetsLost,
                s.rttMs, s.jitterMs, ready ? "ready" : "not ready", left);
        fprintf(stderr, "rig: %d requests, %d resent, %d keyframes asked, %d reports, %d arrival reports, %d inputs\n", int(rig.naks), int(rig.resent), int(rig.keys), int(rig.reports),
                int(rig.arrivals), int(rig.inputs));
        rig.quit = true;
        if (rig.sender.joinable()) rig.sender.join();
        e->close().then(&app, [&] {
            fprintf(stderr, "player: closed\n");
            mouse.stop(); // it speaks to the engine
            delete e;
            rig.pc->close();
            app.quit();
        });
    });
    return app.exec();
}
