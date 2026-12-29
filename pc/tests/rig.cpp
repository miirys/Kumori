// A pretend rig for the native route, and a run of the real engine against it over this computer's
// own network. It shows that the two ends of the handshake, the encryption, the channels, the
// repair of lost packets and the teardown fit together. It says nothing about NVIDIA's servers.
//
//   rig CLIP.h264 [seconds] [fec percent] [lost in a thousand]
//
// The clip is H.264 with an access unit delimiter before each picture:
//   ffmpeg -f lavfi -i testsrc2=s=1280x720:r=60 -t 5 -c:v libx264 -tune zerolatency
//          -g 30 -bsf:v h264_metadata=aud=insert clip.h264
// One that ends in .h265 is played as HEVC with ten bits.

#include "pretend.h"
#include "stream/Engine.h"
#include "stream/RemoteInput.h"
#include "stream/media/Hardware.h"
#include "stream/media/PictureFeed.h"
#include "stream/nvst/Fec.h"
#include "stream/nvst/Stun.h"
#include "stream/nvst/Udp.h"

#include <QDir>
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QProcess>
#include <QSslKey>
#include <QTemporaryDir>
#include <QTimer>
#include <QWebSocket>
#include <QWebSocketServer>

#include <openssl/ssl.h>
#include <opus.h>
#include <srtp2/srtp.h>
#include <usrsctp.h>

#include <cmath>
#include <map>
#include <mutex>
#include <thread>

using namespace kumori;
using namespace Qt::StringLiterals;
using namespace std::chrono_literals;

static const std::string Password = "a-password-only-for-this-test";
static const QByteArray Payload = "00000000000000ff";

// ---- The rig ----

struct Rig {
    // Settings and what the player announced.
    QByteArray clip;
    int percent = 0, lossPerThousand = 0;
    std::string user;
    Bytes key;
    std::atomic<bool> playing{false}, quit{false};

    Udp port; // for both of the player's sockets, told apart by the names they give
    std::mutex lock;
    Peer videoPeer, bundlePeer;
    std::map<std::uint16_t, Bytes> sent;
    std::vector<std::uint16_t> again;
    std::atomic<int> resent{0}, acks{0}, keys{0}, qos{0}, inputs{0}, pads{0}, reports{0}, punched{0}, wrongName{0};
    std::atomic<bool> control{false};
    // The pointer, as a real rig has it: told 2 it names the pointer and every change, told 1 it says
    // "hidden" once, told nothing it says nothing. It keeps both settings for the next stream of the
    // session, and KEPT="0 2" starts it with those. POINTER=hidden is a game in mouse-look.
    int capture = 3, mimic = 0;
    std::uint32_t channels = 0;
    std::atomic<int> pictureCount{0};
    void namePointer(bool shown)
    {
        Writer w;
        w.le(std::uint32_t(shown));
        if (shown) w.le(std::uint16_t(32780)).le(std::uint16_t(32790)).u8(1);
        say(0x10f, w);
        fprintf(stderr, "rig: pointer %s, settings %d and %d\n", shown ? "named" : "hidden", capture, mimic);
    }
    std::atomic<bool> shared{false}; // the pictures go to the bundle's socket
    std::array<std::uint8_t, 44> soundKey{};
    std::atomic<bool> soundKeyed{false};

    // RIG=away has the network gone from the third second to the seventh, both ways, with more pictures
    // missed than their numbers can tell.
    std::chrono::steady_clock::time_point playedAt{};
    std::atomic<bool> back{false}, offended{false};
    // What a real rig does when the port changes under way is not known. Without MOVES it keeps to the
    // first. "1" answers whoever spoke last. "2" takes offence at the second port and is silent from then
    // on. The others are like "1", but: "3" sends sound and pictures to the first port all the same, "4" sends
    // none while another port has the word, "5" says two seconds after PLAY that another device came, and
    // "6" falls silent then. SLOW=ms is how much later it hears the first port than the others.
    const QByteArray moves = qgetenv("MOVES");
    const int slow = qEnvironmentVariableIntValue("SLOW");
    Peer firstPeer;
    bool moved() const { return bundlePeer.port != firstPeer.port; }
    bool minds() const { return playing && moved() && std::chrono::steady_clock::now() - playedAt > 2s; }
    bool gone(bool media = false) const
    {
        static const bool away = qgetenv("RIG") == "away";
        const auto since = std::chrono::steady_clock::now() - playedAt;
        return (away && playing && since >= 3s && since < 7s) || (moves == "4" && media && moved()) || (moves == "6" && offended);
    }

    const Peer& pictures() const { return !shared ? videoPeer : moves == "3" ? firstPeer : bundlePeer; }

    SSL_CTX* context = nullptr;
    std::string fingerprint;
    SSL* ssl = nullptr;
    std::recursive_mutex tls;
    srtp_ctx_t* audio = nullptr;
    struct socket* listening = nullptr;
    struct socket* association = nullptr;
    std::thread videoThread, bundleThread;

    void prepare()
    {
        port.open(1 << 20);
        auto [k, x] = identity();
        context = SSL_CTX_new(DTLS_server_method());
        SSL_CTX_use_certificate(context, x);
        SSL_CTX_use_PrivateKey(context, k);
        SSL_CTX_set_tlsext_use_srtp(context, "SRTP_AEAD_AES_256_GCM");
        SSL_CTX_set_verify(context, SSL_VERIFY_PEER, [](int, X509_STORE_CTX*) { return 1; });
        std::uint8_t d[32];
        unsigned n = 0;
        X509_digest(x, EVP_sha256(), d, &n);
        fingerprint = QByteArray(reinterpret_cast<char*>(d), 32).toHex(':').toStdString();
        srtp_init();
        usrsctp_init(0, [](void* self, void* data, std::size_t size, std::uint8_t, std::uint8_t) {
            auto& r = *static_cast<Rig*>(self);
            std::scoped_lock hold(r.tls);
            SSL_write(r.ssl, data, int(size));
            r.flush();
            return 0;
        }, nullptr);
        usrsctp_register_address(this);
        listening = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP, nullptr, nullptr, 0, nullptr);
        usrsctp_set_non_blocking(listening, 1);
        sctp_initmsg init{};
        init.sinit_num_ostreams = init.sinit_max_instreams = 32;
        usrsctp_setsockopt(listening, IPPROTO_SCTP, SCTP_INITMSG, &init, sizeof init);
        sockaddr_conn a{};
        a.sconn_family = AF_CONN;
        a.sconn_port = htons(5000);
        a.sconn_addr = this;
        usrsctp_bind(listening, reinterpret_cast<sockaddr*>(&a), sizeof a);
        usrsctp_listen(listening, 1);
    }

    void flush()
    {
        std::uint8_t out[4096];
        // One record in a datagram.
        for (int n; (n = BIO_read(SSL_get_wbio(ssl), out, sizeof out)) > 0;) {
            Reader r(View(out, std::size_t(n)));
            while (r.left() >= 13) {
                const View rest = r.rest();
                const std::size_t size = 13 + (std::size_t(rest[11]) << 8 | rest[12]);
                const View record = r.bytes(std::min(size, rest.size()));
                if (!gone()) port.send(record, bundlePeer);
            }
        }
    }

    void say(std::uint16_t code, View payload)
    {
        const Bytes m = Writer().le(code).le(std::uint16_t(payload.size())).bytes(payload).take();
        sctp_sndinfo i{};
        i.snd_ppid = htonl(53);
        usrsctp_sendv(association, m.data(), m.size(), nullptr, 0, &i, sizeof i, SCTP_SENDV_SNDINFO, 0);
    }

    // RIG=gap skips numbers 101 through 104 without breaking the clip.
    const bool gap = qgetenv("RIG") == "gap";
    std::uint32_t paced = 0;
    std::atomic<int> pacings{0}, badPacings{0};
    void checkPacing(Reader& p, std::size_t size)
    {
        const auto kind = p.le<std::uint32_t>(), zero = p.le<std::uint32_t>(), count = p.le<std::uint32_t>(), first = p.le<std::uint32_t>(), slack = p.le<std::uint32_t>(), wait = p.le<std::uint32_t>();
        const auto last = first + count - 1;
        const bool good = size == 28 && kind == 5 && !zero && count >= 1 && count <= 16 && first > paced && (!gap || last <= 100 || first >= 105) && slack >= 16000 && slack <= 48000 && wait <= 1'000'000;
        if (gap && paced && paced <= 100 && last >= 105) fprintf(stderr, "rig: pacing after gap from %u\n", first);
        ++(good ? pacings : badPacings);
        if (!good) fprintf(stderr, "rig: a wrong pacing report: %u pictures from %u after %u, slack %u, wait %u\n", count, first, paced, slack, wait);
        paced = last;
    }

    void hear(int stream, std::uint32_t ppid, View m)
    {
        if (ppid == 50) {
            if (m[0] != 3) return;
            const std::uint8_t ack = 2;
            sctp_sndinfo i{};
            i.snd_sid = std::uint16_t(stream);
            i.snd_ppid = htonl(50);
            usrsctp_sendv(association, &ack, 1, nullptr, 0, &i, sizeof i, SCTP_SENDV_SNDINFO, 0);
            channels |= 1u << stream;
            if (stream == 0) {
                control = true;
                say(0x20e, Writer().le(std::uint16_t(3)));
                say(0x101, Writer().zeros(4).le(std::uint32_t(12)).le(std::uint32_t(31)).le(std::uint32_t(0)).le(std::uint32_t(3)).le(std::uint32_t(100)).le(std::uint32_t(99)).le(std::uint32_t(98)).zeros(48));
                say(0x103, Writer().text("{\"messageType\":\"SESSION_LENGTH_TIMER\",\"beforeEventMS\":600000}"));
                say(0x10b, Writer().le(std::uint16_t(1)).le(std::uint16_t(6)).le(std::uint16_t(0)).le(std::uint16_t(65535)).le(std::uint16_t(0)));
            }
            return;
        }
        if (stream == 14) {
            ++reports;
            return;
        }
        Reader r(m);
        while (r.left() >= 4) {
            const auto code = r.le<std::uint16_t>(), size = r.le<std::uint16_t>();
            Reader p(r.bytes(size));
            if (code == 0x200 && qgetenv("RIG") == "taken") say(0x109, Writer().be(std::uint32_t(0x8003001e)));
            if (code == 0x203) checkPacing(p, size);
            if (code == 0x204) ++acks;
            else if (code == 0x207) ++qos;
            else if (code == 0x206) {
                ++inputs;
                const auto since = std::chrono::steady_clock::now() - playedAt;
                if (qgetenv("RIG") == "away" && playing && since >= 7s && !back.exchange(true)) fprintf(stderr, "rig: input again %d ms after the network\n", int(std::chrono::duration_cast<std::chrono::milliseconds>(since - 7s).count()));
            }
            else if (code == 0x20d) ++pads;
            else if (code == 0x302) ++keys;
            else if (code == 0x308) {
                capture = p.u8();
                fprintf(stderr, "rig: pointer in the video %d\n", capture);
            } else if (code == 0x30d) {
                mimic = p.u8();
                fprintf(stderr, "rig: pointer shapes %d\n", mimic);
                if (mimic) namePointer(mimic == 2 && qgetenv("POINTER") != "hidden");
            }
            else if (code == 0x317) {
                p.skip(2);
                for (int n = p.u8(); n > 0; --n) {
                    const auto first = p.le<std::uint16_t>();
                    const auto mask = p.le<std::uint64_t>();
                    std::scoped_lock hold(lock);
                    again.push_back(first);
                    for (int b = 0; b < 64; ++b) if (mask >> b & 1) again.push_back(std::uint16_t(first + b + 1));
                }
            }
        }
    }

    void runBundle()
    {
        std::array<std::uint8_t, 4096> buffer;
        bool shaken = false;
        OpusEncoder* encoder = opus_encoder_create(48000, 2, OPUS_APPLICATION_AUDIO, nullptr);
        std::uint16_t sequence = 0;
        std::uint32_t samples = 0;
        auto soundAt = std::chrono::steady_clock::now();
        const std::string expected = "0000000000000100:" + user;
        while (!quit) {
            port.wait(2);
            for (Peer from;;) {
                auto d = port.read(buffer, &from);
                if (d.empty()) break;
                if (gone() || offended) continue;
                if (stun::isRequest(d)) {
                    Reader r(d);
                    r.skip(22);
                    const View name = r.bytes(r.be<std::uint16_t>());
                    const std::string who(name.begin(), name.end());
                    std::scoped_lock hold(lock);
                    if (who == Payload.toStdString() + ":" + user) videoPeer = from;
                    else if (who != expected) ++wrongName;
                    else if (!punched++) bundlePeer = firstPeer = from;
                    else if (from.port != bundlePeer.port && !moves.isEmpty()) moves == "2" ? void(offended = true) : void(bundlePeer = from);
                    continue;
                }
                if (d[0] < 20 || d[0] > 63) continue;
                if (slow && shaken && !playing && from.port == firstPeer.port) std::this_thread::sleep_for(std::chrono::milliseconds(slow));
                std::scoped_lock hold(tls);
                if (!ssl) {
                    ssl = SSL_new(context);
                    SSL_set_bio(ssl, BIO_new(BIO_s_mem()), BIO_new(BIO_s_mem()));
                    BIO_set_mem_eof_return(SSL_get_rbio(ssl), -1);
                    SSL_set_options(ssl, SSL_OP_NO_QUERY_MTU);
                    SSL_set_mtu(ssl, 1200);
                    SSL_set_accept_state(ssl);
                }
                BIO_write(SSL_get_rbio(ssl), d.data(), int(d.size()));
                if (!shaken) {
                    shaken = SSL_do_handshake(ssl) == 1;
                    flush();
                    if (shaken) {
                        std::uint8_t k[88];
                        SSL_export_keying_material(ssl, k, sizeof k, "EXTRACTOR-dtls_srtp", 19, nullptr, 0, 0);
                        std::memcpy(soundKey.data(), k + 32, 32);
                        std::memcpy(soundKey.data() + 32, k + 76, 12);
                        srtp_policy_t policy{};
                        srtp_crypto_policy_set_aes_gcm_256_16_auth(&policy.rtp);
                        srtp_crypto_policy_set_aes_gcm_256_16_auth(&policy.rtcp);
                        policy.ssrc.type = ssrc_any_outbound;
                        policy.key = soundKey.data();
                        srtp_create(&audio, &policy);
                        soundKeyed = true;
                    }
                }
                std::array<std::uint8_t, 4096> record;
                for (int n; shaken && (n = SSL_read(ssl, record.data(), int(record.size()))) > 0;) usrsctp_conninput(this, record.data(), std::size_t(n), 0);
            }
            if (!association) association = usrsctp_accept(listening, nullptr, nullptr);
            if (association) {
                usrsctp_set_non_blocking(association, 1);
                std::array<std::uint8_t, 8192> m;
                while (true) {
                    sockaddr_conn from;
                    socklen_t fromSize = sizeof from;
                    sctp_rcvinfo info{};
                    socklen_t infoSize = sizeof info;
                    unsigned type = 0;
                    int flags = 0;
                    static bool asked = [&] { int on = 1; return usrsctp_setsockopt(association, IPPROTO_SCTP, SCTP_RECVRCVINFO, &on, sizeof on) == 0; }();
                    (void)asked;
                    const auto n = usrsctp_recvv(association, m.data(), m.size(), reinterpret_cast<sockaddr*>(&from), &fromSize, &info, &infoSize, &type, &flags);
                    if (n <= 0) break;
                    if (!(flags & MSG_NOTIFICATION)) hear(info.rcv_sid, ntohl(info.rcv_ppid), View(m.data(), std::size_t(n)));
                }
            }
            if (moves == "6" && minds()) offended = true;
            if (moves == "5" && minds() && !offended.exchange(true)) say(0x109, Writer().be(std::uint32_t(0x8003001e)));
            // Sound: a tone, each packet with a copy of the one before.
            while (audio && std::chrono::steady_clock::now() >= soundAt) {
                soundAt += 5ms;
                static Bytes before;
                float pcm[480];
                for (int i = 0; i < 240; ++i) pcm[2 * i] = pcm[2 * i + 1] = float(0.2 * std::sin((samples + std::uint32_t(i)) * 0.0575));
                std::uint8_t coded[400];
                const int n = opus_encode_float(encoder, pcm, 240, coded, sizeof coded);
                Writer w(1400);
                w.u8(0x80).u8(63).be(sequence++).be(samples).be(std::uint32_t(0x1234));
                if (!before.empty()) {
                    const std::uint32_t head = std::uint32_t(0x80 | 111) << 24 | 240u << 10 | std::uint32_t(before.size());
                    w.be(head);
                }
                w.u8(111).bytes(before).bytes({coded, std::size_t(n)});
                before.assign(coded, coded + n);
                samples += 240;
                Bytes out = w.take();
                int size = int(out.size());
                out.resize(out.size() + 32);
                srtp_protect(audio, out.data(), &size);
                if (sequence % 40 && !gone(true)) port.send(View(out.data(), std::size_t(size)), moves == "3" ? firstPeer : bundlePeer);
            }
        }
        opus_encoder_destroy(encoder);
    }

    void runVideo()
    {
        const auto coded = picturesOf(clip);
        srtp_policy_t policy{};
        // RIG=long locks the pictures with the longer proof and does not say so. RIG=silent sends none.
        // Asked for one socket (WAY=0) it does what a real one did: they go to the bundle's socket,
        // locked with the sound's key. RIG=shared offers that by itself and RIG=nameless names no
        // place for them. Both keep the pictures' own key.
        const bool own = !shared || qgetenv("RIG") == "shared" || qgetenv("RIG") == "nameless";
        while (!own && !soundKeyed && !quit) std::this_thread::sleep_for(1ms);
        if (!own || qgetenv("RIG") == "long") srtp_crypto_policy_set_aes_gcm_256_16_auth(&policy.rtp);
        else srtp_crypto_policy_set_aes_gcm_256_8_auth(&policy.rtp);
        policy.rtcp = policy.rtp;
        policy.ssrc.type = ssrc_any_outbound;
        policy.key = own ? key.data() : soundKey.data();
        policy.window_size = 1024;
        policy.allow_repeat_tx = 1;
        srtp_ctx_t* srtp = nullptr;
        srtp_create(&srtp, &policy);
        std::uint16_t sequence = 65000; // so that it wraps early on
        std::uint32_t place = 0xfffff0, index = 1;
        unsigned dice = 1;
        bool jumped = false;
        const auto send = [&](Bytes packet, bool first) {
            int size = int(packet.size());
            const std::uint16_t s = std::uint16_t(packet[2] << 8 | packet[3]);
            packet.resize(packet.size() + 32);
            srtp_protect(srtp, packet.data(), &size);
            packet.resize(std::size_t(size));
            dice = dice * 1103515245 + 12345;
            if (first && int(dice >> 8 & 0x3ff) < lossPerThousand) {
                std::scoped_lock hold(lock);
                sent[s] = packet;
                return;
            }
            std::scoped_lock hold(lock);
            if (!gone(true)) port.send(packet, pictures());
            sent[s] = std::move(packet);
            if (sent.size() > 4000) sent.erase(sent.begin());
        };
        auto due = std::chrono::steady_clock::now();
        while (!quit) {
            std::this_thread::sleep_for(500us);
            {
                std::scoped_lock hold(lock);
                for (auto s : std::exchange(again, {})) if (const auto it = sent.find(s); it != sent.end()) {
                    port.send(it->second, pictures());
                    ++resent;
                }
            }
            if (!playing || !pictures().port || qgetenv("RIG") == "silent" || (moves == "4" && moved())) {
                due = std::chrono::steady_clock::now();
                continue;
            }
            if (std::chrono::steady_clock::now() < due) continue;
            due += 16667us;
            if (gone() && !jumped) {
                jumped = true;
                for (int i = 0; i < 2; ++i) {
                    sequence = std::uint16_t(sequence + 25000);
                    Bytes b = Writer(64).u8(0x90).u8(96).be(sequence).be(index * 1500).be(std::uint32_t(0xabcd)).be(std::uint16_t(0x4753)).be(std::uint16_t(4)).zeros(32).take();
                    int size = int(b.size());
                    b.resize(b.size() + 32);
                    srtp_protect(srtp, b.data(), &size);
                }
            }
            const QByteArray picture = QByteArray(8, '\2') + coded[(index - 1) % coded.size()];
            constexpr int Room = 1200;
            const int count = int((picture.size() + Room - 1) / Room), blocks = std::clamp((count + 99) / 100, 1, 4);
            std::uint32_t stamp = index * 1500;
            for (int b = 0, done = 0; b < blocks; ++b) {
                const int here = (count - done) / (blocks - b), repairs = percent ? (here * percent + 99) / 100 : 0;
                std::vector<View> sources;
                for (int i = 0; i < here; ++i) {
                    const auto from = qsizetype(done + i) * Room;
                    sources.emplace_back(reinterpret_cast<const std::uint8_t*>(picture.constData()) + from, std::size_t(std::min<qsizetype>(Room, picture.size() - from)));
                }
                for (int i = 0; i < here + repairs; ++i) {
                    Writer w(1300);
                    const bool repair = i >= here;
                    const std::uint32_t flags = 1u | (done + i == count - 1 && !repair ? 2u : 0) | (b == 0 && i == 0 ? 4u : 0) | std::uint32_t(b) << 28 | std::uint32_t(blocks - 1) << 30;
                    w.u8(0x90).u8(96).be(sequence++).be(stamp).be(std::uint32_t(0xabcd)).be(std::uint16_t(0x4753)).be(std::uint16_t(4));
                    w.le(std::uint32_t(repair ? 0 : place++ << 8)).le(gap && index > 100 ? index + 4 : index).le(flags).le(std::uint32_t(percent) << 4 | std::uint32_t(i) << 12 | std::uint32_t(here) << 22);
                    if (repair) w.bytes(fec::parity(sources, i - here, repairs, Room));
                    else w.bytes(sources[std::size_t(i)]);
                    send(w.take(), true);
                }
                done += here;
            }
            ++index;
            ++pictureCount;
        }
        srtp_dealloc(srtp);
    }
};

static int serve(const QStringList& args)
{
    Rig rig;
    QFile f(args[2]);
    if (!f.open(QIODevice::ReadOnly)) return 2;
    rig.clip = f.readAll();
    rig.percent = args[4].toInt();
    rig.lossPerThousand = args[5].toInt();
    rig.prepare();
    if (const auto kept = qgetenv("KEPT").split(' '); kept.size() == 2) rig.capture = kept[0].toInt(), rig.mimic = kept[1].toInt();
    QWebSocketServer server(u"rig"_s, QWebSocketServer::SecureMode);
    if (!QFile::exists(args[3] + u"/cert.pem"_s)) trustIdentity(args[3]);
    QFile c(args[3] + u"/cert.pem"_s), k(args[3] + u"/key.pem"_s);
    if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly)) return 2;
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setLocalCertificate(QSslCertificate(&c));
    tls.setPrivateKey(QSslKey(&k, QSsl::Ec));
    tls.setPeerVerifyMode(QSslSocket::VerifyNone);
    server.setSslConfiguration(tls);
    // RIG_AT=address is where it is to be found on a network of its own (internet.h).
    const QByteArray place = qEnvironmentVariableIsSet("RIG_AT") ? qgetenv("RIG_AT").split(':').first() : QByteArray("127.0.0.1");
    server.listen(place == "127.0.0.1" ? QHostAddress::LocalHost : QHostAddress::AnyIPv4);
    QObject::connect(&server, &QWebSocketServer::newConnection, [&] {
        auto* s = server.nextPendingConnection();
        fprintf(stderr, "rig: connected, path %s, session header %d\n", qPrintable(s->requestUrl().path()), s->request().rawHeader("x-nv-sessionid") == "session-1");
        QObject::connect(s, &QWebSocket::textMessageReceived, [&rig, &place, s](const QString& text) {
            const auto method = text.section(u' ', 0, 0);
            const auto header = [&](QLatin1StringView name) {
                for (const auto& l : text.split(u"\r\n"_s)) if (l.startsWith(name + u':')) return l.sliced(name.size() + 1).trimmed();
                return QString();
            };
            QByteArray more, body;
            int code = 200;
            if (method != u"GET_PARAMETER") fprintf(stderr, "rig: %s\n", qPrintable(text.section(u"\r\n"_s, 0, 0)));
            if (method == u"DESCRIBE") {
                more = "Session: abc;timeout=60\r\n";
                body = QByteArray("v=0\r\na=x-nv-general.pingVersion:6\r\na=x-nv-general.enableUnifiedSocket:") + (qgetenv("RIG") == "shared" ? "1" : "0") + "\r\na=x-nv-runtime.mouseCursorCapture:" + QByteArray::number(rig.capture) + "\r\na=x-nv-runtime.mimicRemoteCursor:" + QByteArray::number(rig.mimic)
                    + "\r\na=x-nv-general.dtlsFingerprintV2:" + QByteArray::fromStdString(rig.fingerprint)
                    + "\r\na=x-nv-general.iceUserNameFragmentV2:rigs\r\na=x-nv-general.icePasswordV2:" + QByteArray::fromStdString(Password)
                    + "\r\na=nv-audio-surround-opus-params: 64204123500;85306123457;\r\n;;\r\nm=video 0 RTP/AVP 96\r\na=control:streamid=video/0\r\n";
            } else if (method == u"SETUP") {
                if (!text.contains(u"streamid=video/0/0"_s) || header("Session"_L1) != u"abc") code = 400;
                if (qgetenv("RIG") == "nameless") more = "Transport:\r\nX-Nv-Ping-Payload: " + Payload + "\r\n";
                else more = "Transport: unicast;X-GS-ServerPort=" + QByteArray::number(rig.port.port()) + ";source=" + place + "\r\nX-Nv-Ping-Payload: " + Payload + "\r\n";
            } else if (method == u"ANNOUNCE") {
                const auto value = [&](const char* name) { return text.section(u"a=x-nv-"_s + QLatin1StringView(name) + u':', 1, 1).section(u"\r\n"_s, 0, 0); };
                const QByteArray key = QByteArray::fromHex(value("runtime.encryptionKey").toLatin1());
                rig.key.assign(key.begin(), key.end());
                rig.key = Writer().bytes(rig.key).zeros(8).be(std::uint32_t(value("runtime.encryptionKeyId").toUInt())).take();
                rig.user = value("general.iceUserNameFragmentV2").toStdString();
                rig.shared = value("general.enableUnifiedSocket") == u"1";
                fprintf(stderr, "rig: asked for %sx%s at %s, %s kbps, %s bits%s\n", qPrintable(value("video[0].clientViewportWd")), qPrintable(value("video[0].clientViewportHt")),
                        qPrintable(value("video[0].maxFPS")), qPrintable(value("video[0].initialBitrateKbps")), qPrintable(value("video[0].bitDepth")), value("video[0].dynamicRangeMode") == u"1" ? " in HDR" : "");
                rig.videoThread = std::thread([&rig] { rig.runVideo(); });
                rig.bundleThread = std::thread([&rig] { rig.runBundle(); });
            } else if (method == u"PLAY") {
                fprintf(stderr, "rig: channels %x before PLAY\n", rig.channels);
                rig.playedAt = std::chrono::steady_clock::now();
                rig.playing = true;
                // RIG=mute closes this connection under way and plays on.
                if (qgetenv("RIG") == "mute") QTimer::singleShot(2500, s, [s] { s->abort(); fprintf(stderr, "rig: closed its line\n"); });
            } else if (method == u"GET_PARAMETER") {
                code = 551;
            }
            // A rig may speak first, and may leave blank lines about. Neither is the answer.
            if (method == u"OPTIONS") s->sendTextMessage(u"\r\nHELLO rig/1 there\nServer: rig\n\n\r\n"_s);
            s->sendTextMessage(QString::fromUtf8("RTSP/1.0 " + QByteArray::number(code) + " X\r\nCSeq: " + header("CSeq"_L1).toUtf8() + "\r\n" + more
                                                 + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body));
            if (method == u"TEARDOWN") {
                fprintf(stderr, "rig: resent %d, acks %d, keyframes asked %d, qos %d, inputs %d, pads %d, rtcp %d, punches %d (%d under a wrong name)\n", int(rig.resent), int(rig.acks),
                        int(rig.keys), int(rig.qos), int(rig.inputs), int(rig.pads), int(rig.reports), int(rig.punched), int(rig.wrongName));
                fprintf(stderr, "rig: keeps %d %d\n", rig.capture, rig.mimic);
                fprintf(stderr, "rig: pacing reports %d, wrong %d\n", int(rig.pacings), int(rig.badPacings));
                QTimer::singleShot(200, [&rig] {
                    rig.quit = true;
                    rig.videoThread.join();
                    rig.bundleThread.join();
                    std::_Exit(0);
                });
            }
        });
    });
    printf("%d %d\n", int(server.serverPort()), int(rig.port.port()));
    fflush(stdout);
    return QCoreApplication::exec();
}

// ---- The player ----

int main(int argc, char** argv)
{
    QGuiApplication app(argc, argv);
    const auto args = app.arguments();
    if (args.value(1) == u"--serve") return serve(args);
    if (args.size() < 2) return 2;
    const int seconds = args.value(2, u"4"_s).toInt();

    // RIG_AT=address:port plays from a rig that is up already, whose identity is in RIG_DIR.
    const QByteArray place = qgetenv("RIG_AT");
    QTemporaryDir temporary;
    const QDir dir(place.isEmpty() ? temporary.path() : qEnvironmentVariable("RIG_DIR"));
    if (place.isEmpty()) trustIdentity(dir.path());
    else {
        auto tls = QSslConfiguration::defaultConfiguration();
        tls.addCaCertificates(QSslCertificate::fromPath(dir.filePath(u"cert.pem"_s)));
        QSslConfiguration::setDefaultConfiguration(tls);
    }

    QProcess rig;
    rig.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    if (place.isEmpty()) {
        rig.start(app.applicationFilePath(), {u"--serve"_s, args[1], dir.path(), args.value(3, u"0"_s), args.value(4, u"0"_s)});
        if (!rig.waitForReadyRead(5000)) return 3;
    }
    const auto line = place.isEmpty() ? QString::fromUtf8(rig.readLine()).trimmed().split(u' ') : QStringList(QString::fromUtf8(place.split(':').last()));
    const QString where = place.isEmpty() ? u"127.0.0.1:"_s + line.first() : QString::fromUtf8(place);

    hardware::describe({.name = u"none"_s, .software = true});
    hardware::look();
    EngineConfig c;
    c.session.id = u"session-1"_s;
    c.session.transport = Transport::Nvst;
    c.session.nativeEndpoints = {u"rtsps://"_s + where};
    c.mode = {1280, 720, 60};
    c.deep = args[1].endsWith(u".h265"_s);
    c.codec = c.deep ? u"auto"_s : u"h264"_s;
    c.volume = 0;
    c.way = qEnvironmentVariableIntValue("WAY");
    c.tryWays = qgetenv("KUMORI_WAYS") != "0";
    c.session.bundlePort = qEnvironmentVariableIsSet("RIG") ? line.value(1).toInt() : 0;
    c.feed = std::make_shared<PictureFeed>();
    int warnings = 0, rumbles = 0;
    bool ready = false, stopped = false;
    auto* e = StreamEngine::make(c, &app);
    QObject::connect(e, &StreamEngine::progress, [](const QString& s) { fprintf(stderr, "player: %s\n", qPrintable(s)); });
    QObject::connect(e, &StreamEngine::inputReady, [&] { ready = true; });
    QObject::connect(e, &StreamEngine::timeWarning, [&](int s) { warnings = s; });
    QObject::connect(e, &StreamEngine::rumble, [&] { ++rumbles; });
    QObject::connect(e, &StreamEngine::stopped, [&](const QString& w, const QString& d) {
        stopped = true;
        fprintf(stderr, "player: stopped: %s (%s)\n", qPrintable(w), qPrintable(d));
    });
    QTimer draw;
    int shown = 0;
    QObject::connect(&draw, &QTimer::timeout, [&] {
        bool more = false;
        if (c.feed->take(more)) c.feed->shown(), ++shown;
    });
    draw.start(5);
    std::array<std::atomic<int>, 3> pointers{};
    e->input()->onCursor([&](InputLink::CursorSource source, View) { ++pointers[std::size_t(source)]; });
    QTimer mouse;
    QObject::connect(&mouse, &QTimer::timeout, [&] {
        const auto l = e->input();
        if (!l->protocolVersion()) return;
        l->sendCommand(InputLink::Lane::Unordered, ri::RemoteInput, Bytes(24));
        l->sendCommand(InputLink::Lane::Unordered, ri::PadEvent, Bytes(48));
    });
    mouse.start(10);
    e->start();
    QTimer::singleShot(seconds * 1000, [&] {
        const auto s = e->stats();
        fprintf(stderr, "player: %lld decoded, %d shown, %lld packets, %lld lost, rtt %.2f ms, jitter %.2f ms, decode %.2f ms by %s, sound %s\n", s.framesDecoded, shown, s.packetsReceived,
                s.packetsLost, s.rttMs, s.jitterMs, s.decodeMs, qPrintable(s.decoder), qPrintable(s.audio));
        fprintf(stderr, "player: input %s, time left %d, rumbles %d, stopped %d, pointers %d and %d, %s\n", ready ? "ready" : "not ready", warnings, rumbles, stopped, pointers[0].load(), pointers[1].load(), e->input()->pointerSeen() ? "seen" : "none seen");
        auto* t = new QElapsedTimer;
        t->start();
        e->close().then(&app, [&, t] {
            fprintf(stderr, "player: closed in %lld ms\n", t->elapsed());
            mouse.stop(); // it speaks to the engine
            e->input()->onCursor({});
            e->deleteLater(); // the rig's last answer can be what brought us here
            rig.waitForFinished(1500);
            app.quit();
        });
    });
    return app.exec();
}
