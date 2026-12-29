#include "stream/nvst/Bundle.h"

#include "core/Thread.h"
#include "stream/nvst/Pictures.h"
#include "stream/nvst/Srtp.h"
#include "stream/nvst/Stun.h"

#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <usrsctp.h>

#include <QByteArrayList>
#include <QLoggingCategory>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <numeric>

#ifdef __linux__
#include <sys/resource.h>
#endif

namespace kumori {

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

static Q_LOGGING_CATEGORY(bundleLog, "kumori.nvst.bundle")

static constexpr std::uint16_t SctpPort = 5000;
static constexpr std::uint32_t Establish = 50, Text = 51, Binary = 53; // what a message is: opening a channel, or data
static constexpr int Mtu = 1200;

struct ChannelKind {
    std::uint16_t number;
    const char* name;
    std::uint8_t kind; // 0 arrives, 1 a number of tries, 2 a time in milliseconds
    std::uint32_t limit;
};
static constexpr ChannelKind Channels[] = {
    {0, "control_channel_reliable", 0, 0},
    {2, "custom_message_on_sctp_private_reliable", 0, 0},
    {4, "custom_message_on_sctp_private_partially_reliable", 2, 300},
    {6, "control_channel_partially_reliable", 2, 300},
    {8, "control_channel_unreliable", 1, 0},
    {10, "input_channel_partially_reliable", 2, 300},
};
static const ChannelKind* kindOf(std::uint16_t number)
{
    const auto it = std::ranges::find(Channels, number, &ChannelKind::number);
    return it == std::end(Channels) ? nullptr : &*it;
}

static View textView(const char* s) { return {reinterpret_cast<const std::uint8_t*>(s), std::strlen(s)}; }

// ---- What the SCTP library calls ----

// It can still have a packet to send from its timer while a stream is being closed, so it goes by
// numbers that are looked up rather than by pointers.
struct SctpHooks {
    static inline std::shared_mutex lock;
    static inline std::map<std::uintptr_t, Bundle*> living;
    static inline std::uintptr_t next = 1;

    static std::uintptr_t add(Bundle* b)
    {
        static const bool once = [] {
            usrsctp_init(0, &SctpHooks::output, nullptr);
            usrsctp_sysctl_set_sctp_ecn_enable(0);
            usrsctp_sysctl_set_sctp_delayed_sack_time_default(20);
            usrsctp_sysctl_set_sctp_rto_min_default(50);
            usrsctp_sysctl_set_sctp_rto_initial_default(300);
            // Each try waits twice as long as the one before, by default for up to a minute. After a
            // short outage input would stay dead for as long again. More tries make up for it.
            usrsctp_sysctl_set_sctp_rto_max_default(1000);
            usrsctp_sysctl_set_sctp_assoc_rtx_max_default(40);
            usrsctp_sysctl_set_sctp_path_rtx_max_default(40);
            return true;
        }();
        (void)once;
        std::scoped_lock hold(lock);
        living[next] = b;
        usrsctp_register_address(reinterpret_cast<void*>(next));
        return next++;
    }
    static void remove(std::uintptr_t id)
    {
        if (!id) return;
        {
            std::scoped_lock hold(lock);
            living.erase(id);
        }
        usrsctp_deregister_address(reinterpret_cast<void*>(id));
    }

    static int output(void* address, void* data, std::size_t size, std::uint8_t, std::uint8_t)
    {
        std::shared_lock hold(lock);
        const auto it = living.find(reinterpret_cast<std::uintptr_t>(address));
        if (it == living.end()) return ENOTCONN;
        Bundle& b = *it->second;
        std::scoped_lock tls(b.m_tls);
        if (!b.m_ssl || !b.m_shaken) return ENOTCONN;
        ERR_clear_error();
        if (b.m_comparing) b.noteBeats({static_cast<const std::uint8_t*>(data), size}, true);
        return SSL_write(b.m_ssl, data, int(size)) > 0 ? 0 : EIO;
    }

    static int receive(struct socket*, union sctp_sockstore, void* data, std::size_t size, sctp_rcvinfo info, int flags, void* owner)
    {
        if (!data) return 1;
        Bundle& b = *static_cast<Bundle*>(owner);
        const View v(static_cast<const std::uint8_t*>(data), size);
        if (flags & MSG_NOTIFICATION) {
            const auto* n = static_cast<const sctp_notification*>(data);
            if (size >= sizeof(sctp_assoc_change) && n->sn_header.sn_type == SCTP_ASSOC_CHANGE) {
                const auto state = n->sn_assoc_change.sac_state;
                if (state == SCTP_COMM_UP) b.m_up = true;
                else if (state == SCTP_COMM_LOST || state == SCTP_SHUTDOWN_COMP || state == SCTP_CANT_STR_ASSOC) b.m_gone = true;
            }
        } else {
            std::scoped_lock hold(b.m_mailLock);
            auto& part = b.m_partial[info.rcv_sid];
            if (part.data.empty()) part = {info.rcv_sid, ntohl(info.rcv_ppid), {}};
            if (part.data.size() + size <= (1u << 20)) part.data.insert(part.data.end(), v.begin(), v.end());
            if (flags & MSG_EOR) {
                b.m_mail.push_back(std::move(part));
                b.m_partial.erase(info.rcv_sid);
            }
        }
        std::free(data);
        return 1;
    }

    // ---- What the TLS library calls: one datagram in, one datagram out ----

    static int write(BIO* bio, const char* data, int size)
    {
        auto* b = static_cast<Bundle*>(BIO_get_data(bio));
        BIO_clear_retry_flags(bio);
        if (!b->m_up) {
            // Said again after a while, it was lost, or the answer was, and which of the two is answered
            // then is anybody's guess. The packets of one step are close together.
            const auto now = Clock::now();
            if (b->m_spoke != Clock::time_point{} && now - b->m_spoke > 20ms) b->m_repeated = true;
            b->m_spoke = now;
        }
        b->m_by.load()->send({reinterpret_cast<const std::uint8_t*>(data), std::size_t(size)}, b->m_deal.peers[0]);
        return size;
    }
    static int read(BIO* bio, char* data, int size)
    {
        auto* b = static_cast<Bundle*>(BIO_get_data(bio));
        BIO_clear_retry_flags(bio);
        const View v = std::exchange(b->m_inbox, {});
        if (v.empty()) {
            BIO_set_retry_read(bio);
            return -1;
        }
        const auto n = std::min(v.size(), std::size_t(size));
        std::memcpy(data, v.data(), n);
        return int(n);
    }
    static long control(BIO*, int what, long, void*)
    {
        switch (what) {
        case BIO_CTRL_FLUSH: return 1;
        case BIO_CTRL_DGRAM_QUERY_MTU:
        case BIO_CTRL_DGRAM_GET_FALLBACK_MTU: return Mtu;
        default: return 0;
        }
    }
    static BIO_METHOD* method()
    {
        static BIO_METHOD* const m = [] {
            auto* made = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "kumori datagrams");
            BIO_meth_set_write(made, write);
            BIO_meth_set_read(made, read);
            BIO_meth_set_ctrl(made, control);
            BIO_meth_set_create(made, [](BIO* bio) {
                BIO_set_init(bio, 1);
                return 1;
            });
            return made;
        }();
        return m;
    }
};

// ---- Life ----

Bundle::~Bundle()
{
    m_quit = true;
    if (m_thread.joinable()) m_thread.join();
    if (m_opening.joinable()) m_opening.join();
    {
        std::unique_lock hold(m_sctp);
        if (m_association) usrsctp_close(std::exchange(m_association, nullptr)); // tells the rig, too
    }
    SctpHooks::remove(m_id);
    std::scoped_lock hold(m_tls);
    if (m_ssl) {
        if (m_shaken) SSL_shutdown(m_ssl);
        SSL_free(m_ssl);
    }
    if (m_context) SSL_CTX_free(m_context);
    if (m_srtp) srtp_dealloc(m_srtp);
}

static std::string fingerprintOf(const X509* certificate)
{
    std::uint8_t digest[EVP_MAX_MD_SIZE];
    unsigned size = 0;
    if (!certificate || !X509_digest(certificate, EVP_sha256(), digest, &size)) return {};
    std::string out;
    static constexpr char Hex[] = "0123456789ABCDEF";
    for (unsigned i = 0; i < size; ++i) {
        if (i) out += ':';
        out += Hex[digest[i] >> 4];
        out += Hex[digest[i] & 15];
    }
    return out;
}

bool Bundle::open(std::unique_ptr<Udp> socket)
{
    m_socket = std::move(socket);
    if (!m_socket) {
        m_socket = std::make_unique<Udp>();
        if (!m_socket->open(8 << 20)) return false;
    }
    m_by = m_socket.get();
    m_context = SSL_CTX_new(DTLS_client_method());
    EVP_PKEY* const key = EVP_EC_gen("P-256");
    X509* const certificate = X509_new();
    bool good = m_context && key && certificate;
    if (good) {
        X509_set_version(certificate, 2);
        ASN1_INTEGER_set(X509_get_serialNumber(certificate), 1);
        X509_gmtime_adj(X509_getm_notBefore(certificate), -3600);
        X509_gmtime_adj(X509_getm_notAfter(certificate), 60 * 60 * 24 * 30);
        X509_set_pubkey(certificate, key);
        X509_NAME* const name = X509_NAME_new();
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char*>("WebRTC"), -1, -1, 0);
        X509_set_subject_name(certificate, name);
        X509_set_issuer_name(certificate, name);
        X509_NAME_free(name);
        good = X509_sign(certificate, key, EVP_sha256()) > 0 && SSL_CTX_use_certificate(m_context, certificate) == 1
            && SSL_CTX_use_PrivateKey(m_context, key) == 1 && SSL_CTX_set_tlsext_use_srtp(m_context, "SRTP_AEAD_AES_256_GCM:SRTP_AES128_CM_SHA1_80") == 0;
        m_fingerprint = fingerprintOf(certificate);
        SSL_CTX_set_min_proto_version(m_context, DTLS1_2_VERSION);
        SSL_CTX_set_max_proto_version(m_context, DTLS1_2_VERSION);
        // Both sides sign their own. What makes the rig the right one is the fingerprint it gave
        // over the encrypted control connection, compared once the handshake is through.
        SSL_CTX_set_verify(m_context, SSL_VERIFY_PEER, [](int, X509_STORE_CTX*) { return 1; });
        SSL_CTX_set_options(m_context, SSL_OP_NO_QUERY_MTU);
    }
    X509_free(certificate);
    EVP_PKEY_free(key);
    return good;
}

const char* Bundle::start(const NvstDeal& deal)
{
    m_deal = deal;
    m_layout = m_wanted > 2 ? deal.audio : AudioLayout{};
    m_ssl = SSL_new(m_context);
    BIO* const bio = m_ssl ? BIO_new(SctpHooks::method()) : nullptr;
    if (!bio) return "no dtls";
    BIO_set_data(bio, this);
    SSL_set_bio(m_ssl, bio, bio);
    SSL_set_mtu(m_ssl, Mtu);
    SSL_set_connect_state(m_ssl);
    // The first hello can leave before the rig listens, and a second until the next would hold up
    // PLAY. OpenSSL gives up after twelve, so the later ones are further apart.
    DTLS_set_timer_cb(m_ssl, [](SSL*, unsigned before) { return before ? std::min(before * 2, 2'000'000u) : 150'000u; });
    m_thread = std::thread([this] { run(); });
    return nullptr;
}

void Bundle::fail(const char* why)
{
    if (std::exchange(m_failed, true) || m_quit) return;
    if (onFailed) onFailed(why);
}

void Bundle::noteAway(double ms)
{
    double crowded = m_crowded;
    long pages = m_pages;
#ifdef __linux__
    if (auto* f = std::fopen("/proc/thread-self/schedstat", "re")) {
        unsigned long long ran = 0, waited = 0;
        if (std::fscanf(f, "%llu %llu", &ran, &waited) == 2) crowded = double(waited) / 1e6;
        std::fclose(f);
    }
    rusage used{};
    if (getrusage(RUSAGE_THREAD, &used) == 0) pages = used.ru_majflt;
#endif
    m_away.times += ms > 4;
    if (ms > m_away.ms) m_away.ms = ms, m_away.crowded = crowded - m_crowded, m_away.pages = pages - m_pages;
    m_crowded = crowded;
    m_pages = pages;
}

void Bundle::run()
{
    nameStreamThread("kumori-bundle");
    const std::string user = m_deal.bundleUser + ":" + m_deal.localUser;
    alignas(16) std::array<std::uint8_t, 4096> buffer;
    const auto began = Clock::now();
    auto punchAt = began, tickAt = began, measureAt = began, looked = began;
    while (!m_quit && !m_failed) {
        const int most = onWait ? onWait() : 5;
        m_by.load()->wait(most);
        const auto now = Clock::now();
        if (const double away = std::chrono::duration<double, std::milli>(now - std::exchange(looked, now)).count() - most; away > 4) noteAway(away);
        if (now >= punchAt) {
            // The first of these is what tells the rig's front door whom the handshake is for.
            for (int i = 0; i < 3; ++i) {
                const Bytes request = stun::request(user, m_deal.remotePassword);
                if (!i) {
                    auto& [name, at] = m_requests[m_request++ % m_requests.size()];
                    std::copy_n(request.begin() + 8, name.size(), name.begin());
                    at = now;
                }
                m_by.load()->send(request, m_deal.peers[0]);
            }
            punchAt = now + (m_shaken ? 100ms : 27ms);
        }
        if (!m_shaken && now - began > 35ms) shake();
        read(*m_by, buffer);
        if (m_chosen) read(m_by == m_socket.get() ? *m_chosen : *m_socket, buffer); // a rig may have pictures for either
        if (m_up && !m_asked) openChannels();
        if (m_comparing) {
            tryWays(user);
            looked = Clock::now();
        }
        if (m_played && m_outcome == Ways::Moved) follow(now);
        if (now >= measureAt) {
            measure();
            noteAway(0);
            measureAt = now + 1s;
        }
        std::vector<Message> mail;
        {
            std::scoped_lock hold(m_mailLock);
            mail.swap(m_mail);
        }
        for (const auto& m : mail) hear(m);
        if (m_gone) fail("the rig closed the control channels");
        if (onTick && now >= tickAt) {
            onTick();
            tickAt = now + 5ms;
        }
    }
}

void Bundle::read(const Udp& socket, std::span<std::uint8_t> buffer)
{
    for (int i = 0; i < 128; ++i) {
        Peer from;
        const auto datagram = socket.read(buffer, &from);
        if (datagram.empty()) break;
        if (!i) m_away.lay = std::max(m_away.lay, socket.layMs());
        if (from.ip != m_deal.peers[0].ip) continue;
        if (datagram[0] >= 20 && datagram[0] <= 63) readRecords(datagram);
        else if (datagram[0] >> 6 == 2) {
            (&socket == m_by ? m_cameBy : m_cameFirst) += datagram.size();
            sound(datagram);
        }
        else if (stun::isMessage(datagram) && !stun::isRequest(datagram)) answered(datagram);
        else if (stun::isRequest(datagram)) socket.send(stun::answer(datagram, from, m_deal.localPassword), from);
    }
}

void Bundle::answered(View reply)
{
    ++m_replies;
    for (auto& [name, at] : m_requests) {
        if (at == Clock::time_point{} || !std::equal(name.begin(), name.end(), reply.begin() + 8)) continue;
        const double ms = std::chrono::duration<double, std::milli>(Clock::now() - std::exchange(at, {})).count();
        m_rtt = m_rtt < 0 ? ms : m_rtt * 0.9 + ms * 0.1;
        return;
    }
}

std::string Bundle::steps() const
{
    std::scoped_lock hold(m_tls);
    QByteArrayList out;
    for (const double ms : m_steps) out << QByteArray::number(ms, 'f', 1);
    return out.isEmpty() ? "none" : out.join(' ').toStdString();
}

void Bundle::measure()
{
    std::shared_lock hold(m_sctp);
    sctp_status status{};
    socklen_t size = sizeof status;
    if (m_association && m_up && usrsctp_getsockopt(m_association, IPPROTO_SCTP, SCTP_STATUS, &status, &size) == 0 && status.sstat_primary.spinfo_srtt) m_channelRtt = status.sstat_primary.spinfo_srtt;
}

// ---- Several ways ----

void Bundle::compare(std::vector<std::pair<int, std::unique_ptr<Udp>>> others, int first)
{
    m_ways.push_back({first, nullptr, m_socket.get(), {}, {}, {}});
    for (auto& [number, socket] : others) {
        auto* const s = socket.get();
        m_ways.push_back({number, std::move(socket), s, {}, {}, {}});
    }
    m_comparing = true; // from here on they are the bundle's thread's
}

// Asks the other end of the association for a sign of life, which SCTP has a message for.
void Bundle::beat()
{
    std::shared_lock hold(m_sctp);
    sctp_paddrparams path{};
    sockaddr_conn address{};
    address.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
    address.sconn_len = sizeof address;
#endif
    address.sconn_port = htons(SctpPort);
    address.sconn_addr = reinterpret_cast<void*>(m_id);
    std::memcpy(&path.spp_address, &address, sizeof address);
    path.spp_flags = SPP_HB_DEMAND;
    if (m_association) usrsctp_setsockopt(m_association, IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS, &path, sizeof path);
}

// The answer repeats the question's mark, so each is known for what it is, wherever and whenever it
// comes. Called with `ours` while m_tls is held.
void Bundle::noteBeats(View packet, bool ours)
{
    constexpr std::uint8_t Question = 4, Answer = 5;
    const auto now = Clock::now();
    std::unique_lock hold(m_tls, std::defer_lock);
    if (!ours) hold.lock();
    for (std::size_t at = 12; at + 4 <= packet.size();) {
        const std::size_t size = std::size_t(packet[at + 2]) << 8 | packet[at + 3];
        if (size < 4 || at + size > packet.size()) break;
        const View mark = packet.subspan(at + 4, size - 4);
        if (ours && packet[at] == Question) m_beats.push_back({Bytes(mark.begin(), mark.end()), m_asker, m_again, now});
        else if (!ours && packet[at] == Answer) {
            if (const auto b = std::ranges::find_if(m_beats, [&](const Beat& b) { return std::ranges::equal(b.mark, mark); }); b != m_beats.end()) {
                auto& way = m_ways[b->way];
                (b->way != m_reader ? way.astray : b->again ? way.again : way.ms).push_back(std::chrono::duration<double, std::milli>(now - b->at).count());
                m_beats.erase(b);
            }
        }
        at += (size + 3) & ~std::size_t(3);
    }
}

// What tells the rig's front door whom the packets from here are for.
void Bundle::open(const Udp& by, const std::string& user, int times)
{
    for (int i = 0; i < times; ++i) by.send(stun::request(user, m_deal.remotePassword), m_deal.peers[0]);
}

void Bundle::tryWays(const std::string& user)
{
    // The rig answers whoever spoke last, so the questions are further apart than two ways can differ
    // by. It is long enough for that between most of them, and an answer that goes astray is not used.
    static constexpr auto Apart = 8ms;
    static constexpr double Slack = 12; // whoever takes this much longer than the first is no better
    static constexpr double Better = 2; // less than this is not worth a change
    static constexpr std::size_t Rivals = 3, Times = 3;
    alignas(16) std::array<std::uint8_t, 4096> buffer;
    std::vector<const Udp*> sockets;
    for (const auto& w : m_ways) sockets.push_back(w.socket);
    const auto pump = [&](Clock::time_point until, auto done) {
        while (!m_quit && !m_failed && !done()) {
            const auto left = std::chrono::ceil<std::chrono::milliseconds>(until - Clock::now()).count();
            if (left <= 0) return;
            const auto there = Udp::wait(sockets, int(left));
            for (m_reader = 0; m_reader < m_ways.size(); ++m_reader) if (there[m_reader]) read(*m_ways[m_reader].socket, buffer);
        }
    };
    // One packet to open the way and one question, which is less than the opening of a stream sends
    // anyway, and what any client with several addresses does.
    const auto ask = [&](std::size_t way, int openings = 1) {
        {
            std::scoped_lock hold(m_tls);
            m_asker = way;
            m_by = m_ways[way].socket;
        }
        open(*m_by, user, openings);
        beat();
    };
    // Until all have answered, or can no longer be better than the first one.
    const auto hear = [&] {
        const auto from = Clock::now();
        const auto until = [&] {
            const auto& first = m_ways[0];
            const double known = first.ms.empty() ? 120 - Slack : std::ranges::min(first.ms);
            return from + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(known + Slack));
        };
        pump(from + 120ms, [&] {
            if (Clock::now() >= until()) return true;
            std::scoped_lock hold(m_tls); // SCTP's own thread can ask as well
            return m_beats.empty();
        });
    };
    const auto began = Clock::now();
    m_again = false;
    for (std::size_t way = 0; way < m_ways.size(); ++way) {
        ask(way);
        pump(Clock::now() + Apart, [] { return false; });
    }
    hear();

    const auto least = [&](std::size_t way) { return m_ways[way].ms.empty() ? 1e9 : std::ranges::min(m_ways[way].ms); };
    std::vector<std::size_t> rivals(m_ways.size() - 1);
    std::iota(rivals.begin(), rivals.end(), 1);
    std::erase_if(rivals, [&](std::size_t way) { return m_ways[way].ms.empty(); });
    const auto follows = rivals.size();
    std::erase_if(rivals, [&](std::size_t way) { return least(way) > least(0) - Better; });
    std::ranges::sort(rivals, {}, least);
    if (rivals.size() > Rivals) rivals.resize(Rivals);
    std::size_t chosen = 0;
    if (!rivals.empty()) {
        // The first answer only says who is worth a closer look. What decides is the middle one of three
        // more, for the first way as well, so that no lucky answer does.
        m_again = true;
        for (std::size_t time = 0; time < Times; ++time) {
            for (std::size_t i = 0; i <= rivals.size(); ++i) {
                ask(i ? rivals[i - 1] : 0);
                pump(Clock::now() + Apart, [] { return false; });
            }
        }
        hear();
        // Of two answers the one that speaks against a change counts.
        const auto middle = [&](std::size_t way) {
            auto all = m_ways[way].again;
            std::ranges::sort(all);
            return all.size() < 2 ? -1 : all[way ? all.size() / 2 : (all.size() - 1) / 2];
        };
        double best = middle(0) - Better;
        for (const auto way : rivals) if (const double ms = middle(way); ms > 0 && ms <= best) best = ms, chosen = way;
        m_again = false;
    }
    // It has to be the last to have spoken, and the rig has to have answered it once more.
    bool there = false;
    for (const auto patience : {60ms, 80ms, 120ms, 200ms}) {
        if (patience >= 120ms) chosen = 0;
        const auto before = m_ways[chosen].ms.size();
        ask(chosen, 3);
        pump(Clock::now() + patience, [&] { return m_ways[chosen].ms.size() > before; });
        if ((there = m_ways[chosen].ms.size() > before)) break;
    }
    const auto list = [](const std::vector<double>& all) {
        QByteArrayList times;
        for (const double ms : all) times << QByteArray::number(ms, 'f', 1);
        return times.join(' ');
    };
    QByteArrayList told;
    for (const auto& w : m_ways) told << QByteArray::number(w.number) + ": " + (w.ms.empty() && w.again.empty() ? "-" : list(w.ms)) + (w.again.empty() ? "" : " then " + list(w.again)) + (w.astray.empty() ? "" : " (" + list(w.astray) + " elsewhere)");
    const bool astray = std::ranges::any_of(m_ways, [](const Way& w) { return !w.astray.empty(); });
    const QByteArray answers = follows ? "the rig answered " + QByteArray::number(qsizetype(follows + !m_ways[0].ms.empty())) + " where they asked"
        : astray ? QByteArray("the rig answered the first one only") : QByteArray("the rig answered none of the others");
    m_compared = (QByteArray::number(qsizetype(m_ways.size())) + " in " + QByteArray::number(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - began).count()) + " ms, " + answers
                  + " | number and ms there and back: " + told.join(", ") + " | " + (chosen ? "went on by number " : "stayed with number ") + QByteArray::number(m_ways[chosen].number)
                  + (there ? "" : ", but the rig fell silent")).toStdString();
    m_outcome = !there ? Ways::Silent : !follows ? Ways::Kept : chosen ? Ways::Moved : Ways::Stayed;
    std::scoped_lock hold(m_tls);
    m_beats.clear();
    m_chosen = std::move(m_ways[chosen].other);
    m_ways.clear();
    m_comparing = false;
}

// A rig can answer on the new way and still send the pictures to the first one. Then nothing is won, and
// a router at home would close that way sooner or later, since nothing goes out by it. The same if
// nothing comes at all. Only as a stream begins.
void Bundle::follow(Clock::time_point now)
{
    static constexpr auto Look = 250ms, Nothing = 2000ms, Watch = 30000ms;
    if (m_playedAt == Clock::time_point{}) {
        m_playedAt = m_heardAt = now;
        m_lookAt = now + Look;
        m_cameBy = m_cameFirst = 0;
        return;
    }
    if (now < m_lookAt || now > m_playedAt + Watch) return;
    if (m_cameBy || m_cameFirst) m_heardAt = now;
    else if (now < m_heardAt + Nothing) return;
    if (m_cameFirst >= m_cameBy) {
        qCInfo(bundleLog) << "ways: back to the first one," << (m_cameFirst ? "the pictures came by it all the same" : "nothing came by the new one");
        m_outcome = Ways::Kept;
        m_by = m_socket.get();
        open(*m_socket, m_deal.bundleUser + ":" + m_deal.localUser, 3);
        return;
    }
    m_cameBy = m_cameFirst = 0;
    m_lookAt = now + Look;
}

// ---- DTLS ----

void Bundle::shake()
{
    bool done = false, broken = false;
    {
        std::scoped_lock hold(m_tls);
        ERR_clear_error();
        DTLSv1_handle_timeout(m_ssl); // sends the last flight again when it has gone unanswered
        const int r = SSL_do_handshake(m_ssl);
        if (r == 1) {
            done = true;
        } else if (const int e = SSL_get_error(m_ssl, r); e != SSL_ERROR_WANT_READ && e != SSL_ERROR_WANT_WRITE) {
            broken = true;
        }
    }
    if (broken) fail("dtls handshake refused");
    if (done) establish();
}

void Bundle::readRecords(View datagram)
{
    {
        std::scoped_lock hold(m_tls);
        m_inbox = datagram;
        if (!m_up && m_spoke != Clock::time_point{}) {
            const double ms = std::chrono::duration<double, std::milli>(Clock::now() - std::exchange(m_spoke, {})).count();
            if (!std::exchange(m_repeated, false)) m_steps.push_back(ms);
        }
    }
    if (!m_shaken) shake();
    while (m_shaken && !m_quit) {
        std::array<std::uint8_t, 4096> record;
        int n = 0;
        {
            std::scoped_lock hold(m_tls);
            ERR_clear_error();
            n = SSL_read(m_ssl, record.data(), int(record.size()));
            if (n <= 0) {
                const int e = SSL_get_error(m_ssl, n);
                m_inbox = {};
                if (e == SSL_ERROR_ZERO_RETURN) m_gone = true;
                break;
            }
        }
        if (m_comparing) noteBeats({record.data(), std::size_t(n)}, false);
        std::shared_lock hold(m_sctp);
        if (m_association) usrsctp_conninput(reinterpret_cast<void*>(m_id), record.data(), std::size_t(n), 0);
    }
    std::scoped_lock hold(m_tls);
    m_inbox = {};
}

void Bundle::establish()
{
    const SRTP_PROTECTION_PROFILE* profile = nullptr;
    srtp_policy_t policy{};
    Bytes keys;
    std::size_t key = 0, salt = 0;
    {
        std::scoped_lock hold(m_tls);
        X509* const theirs = SSL_get1_peer_certificate(m_ssl);
        std::string print = fingerprintOf(theirs);
        X509_free(theirs);
        const auto upper = [](std::string s) {
            std::ranges::transform(s, s.begin(), [](unsigned char c) { return char(std::toupper(c)); });
            return s;
        };
        if (print.empty() || print != upper(m_deal.remoteFingerprint)) return fail("the rig's certificate is not the announced one");
        profile = SSL_get_selected_srtp_profile(m_ssl);
        if (profile) {
            const auto id = srtp_profile_t(profile->id);
            key = srtp_profile_get_master_key_length(id);
            salt = srtp_profile_get_master_salt_length(id);
            keys.resize(2 * (key + salt));
            if (srtp_crypto_policy_set_from_profile_for_rtp(&policy.rtp, id) != srtp_err_status_ok || srtp_crypto_policy_set_from_profile_for_rtcp(&policy.rtcp, id) != srtp_err_status_ok
                || SSL_export_keying_material(m_ssl, keys.data(), keys.size(), "EXTRACTOR-dtls_srtp", 19, nullptr, 0, 0) != 1)
                profile = nullptr;
        }
        m_shaken = true;
    }
    if (!profile) return fail("no keys for the sound");
    // Ours, theirs, our salt, their salt. Only theirs is needed, because nothing is sent.
    Bytes master(keys.begin() + std::ptrdiff_t(key), keys.begin() + std::ptrdiff_t(2 * key));
    master.insert(master.end(), keys.begin() + std::ptrdiff_t(2 * key + salt), keys.end());
    policy.ssrc.type = ssrc_any_inbound;
    policy.key = master.data();
    policy.window_size = 4096; // packets sent again come long after their neighbours
    if (!openSrtp(&m_srtp, policy)) return fail("srtp refused the sound's key");
    makeAudio();

    m_id = SctpHooks::add(this);
    auto* const s = usrsctp_socket(AF_CONN, SOCK_STREAM, IPPROTO_SCTP, &SctpHooks::receive, nullptr, 0, this);
    if (!s) return fail("no sctp");
    {
        std::unique_lock hold(m_sctp);
        m_association = s;
    }
    usrsctp_set_non_blocking(s, 1);
    const auto option = [s](int level, int name, const auto& value) { usrsctp_setsockopt(s, level, name, &value, sizeof value); };
    option(SOL_SOCKET, SO_LINGER, linger{1, 0});
    option(IPPROTO_SCTP, SCTP_NODELAY, int(1));
    option(IPPROTO_SCTP, SCTP_RECVRCVINFO, int(1));
    sctp_event event{};
    event.se_assoc_id = SCTP_ALL_ASSOC;
    event.se_type = SCTP_ASSOC_CHANGE;
    event.se_on = 1;
    option(IPPROTO_SCTP, SCTP_EVENT, event);
    sctp_initmsg streams{};
    streams.sinit_num_ostreams = streams.sinit_max_instreams = 32;
    option(IPPROTO_SCTP, SCTP_INITMSG, streams);
    sockaddr_conn address{};
    address.sconn_family = AF_CONN;
#ifdef HAVE_SCONN_LEN
    address.sconn_len = sizeof address;
#endif
    address.sconn_port = htons(SctpPort);
    address.sconn_addr = reinterpret_cast<void*>(m_id);
    sctp_paddrparams path{};
    std::memcpy(&path.spp_address, &address, sizeof address);
    path.spp_flags = SPP_PMTUD_DISABLE;
    path.spp_pathmtu = Mtu - 60; // what DTLS adds has to fit as well
    if (usrsctp_bind(s, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0) return fail("sctp would not bind");
    if (usrsctp_connect(s, reinterpret_cast<sockaddr*>(&address), sizeof address) != 0 && errno != EINPROGRESS) return fail("sctp would not connect");
    option(IPPROTO_SCTP, SCTP_PEER_ADDR_PARAMS, path);
}

// ---- Channels ----

void Bundle::openChannels()
{
    m_asked = true;
    std::uint32_t asking = 0;
    for (const auto& c : Channels) {
        asking |= 1u << c.number;
        Writer w;
        w.u8(3).u8(c.kind).be(std::uint16_t(0)).be(c.limit).be(std::uint16_t(std::strlen(c.name))).be(std::uint16_t(0)).bytes(textView(c.name));
        if (!put(c.number, Establish, w)) return fail("a control channel would not open");
    }
    m_asking = asking;
}

bool Bundle::put(std::uint16_t channel, std::uint32_t kind, View data, Manner manner)
{
    std::shared_lock hold(m_sctp);
    if (!m_association || !m_up || data.empty()) return false;
    sctp_sendv_spa how{};
    how.sendv_flags = SCTP_SEND_SNDINFO_VALID;
    how.sendv_sndinfo.snd_sid = channel;
    how.sendv_sndinfo.snd_ppid = htonl(kind);
    if (const auto* c = kindOf(channel); c && c->kind && kind != Establish) {
        how.sendv_flags |= SCTP_SEND_PRINFO_VALID;
        how.sendv_prinfo.pr_policy = c->kind == 1 ? SCTP_PR_SCTP_RTX : SCTP_PR_SCTP_TTL;
        how.sendv_prinfo.pr_value = c->limit;
        if (manner != InTurn) how.sendv_sndinfo.snd_flags |= SCTP_UNORDERED;
        if (manner == Once) how.sendv_prinfo.pr_policy = SCTP_PR_SCTP_RTX, how.sendv_prinfo.pr_value = 0;
    }
    return usrsctp_sendv(m_association, data.data(), data.size(), nullptr, 0, &how, sizeof how, SCTP_SENDV_SPA, 0) == std::ptrdiff_t(data.size());
}

bool Bundle::send(Channel channel, View message, Manner how) { return isOpen(channel) && put(channel, Binary, message, how); }

bool Bundle::command(Channel channel, std::uint16_t code, View payload, Manner how)
{
    if (payload.size() > 0xffff) return false;
    Writer w(4 + payload.size());
    w.le(code).le(std::uint16_t(payload.size())).bytes(payload);
    const bool sent = send(channel, w, how);
    std::scoped_lock hold(m_sentLock);
    auto& s = m_sent[code];
    ++(sent ? s.messages : s.failed);
    s.bytes += w.size();
    return sent;
}

std::map<std::uint16_t, Bundle::Sent> Bundle::sent() const
{
    std::scoped_lock hold(m_sentLock);
    return m_sent;
}

void Bundle::hear(const Message& m)
{
    const auto* const known = kindOf(m.channel);
    if (!known || m.data.empty()) return;
    if (m.kind == Establish) {
        if (m.data[0] == 3) put(m.channel, Establish, Bytes{2}); // it opened the same one from its side
        else if (m.data[0] != 2) return;
    } else if (m.kind != Binary) {
        return;
    }
    m_open |= 1u << m.channel;
    if (m.kind != Binary || !onCommand) return;
    // One message can carry several commands.
    Reader r(m.data);
    while (r.left() >= 4) {
        const auto code = r.le<std::uint16_t>(), size = r.le<std::uint16_t>();
        const View payload = r.bytes(size);
        if (!r.ok()) break;
        onCommand(code, payload);
    }
}

// ---- Sound ----

void Bundle::makeAudio()
{
    if (!m_layout) return;
    // Opening the sound device can take a moment, and neither input nor pictures may wait for it.
    // When the rig changes its mind meanwhile, the new thread waits for the old one.
    m_opening = std::thread([this, layout = *m_layout, before = std::move(m_opening)]() mutable {
        if (before.joinable()) before.join();
        auto audio = std::make_unique<AudioOut>(layout, m_volume);
        std::scoped_lock hold(m_audioLock);
        audio->setVolume(m_volume);
        m_audio.swap(audio);
        m_heard = layout.channels;
    });
}

void Bundle::setLayout(const AudioLayout& layout)
{
    if (m_layout && m_layout->channels == layout.channels && m_layout->streams == layout.streams && m_layout->coupled == layout.coupled && m_layout->mapping == layout.mapping) return;
    m_layout = layout;
    makeAudio();
}

void Bundle::setVolume(float volume)
{
    m_volume = volume;
    std::scoped_lock hold(m_audioLock);
    if (m_audio) m_audio->setVolume(volume);
}

void Bundle::sound(std::span<std::uint8_t> packet)
{
    if (packet.size() < 12 || (packet[1] >= 192 && packet[1] <= 223)) return;
    // With one socket for everything the pictures come here too, locked with the sound's key or with
    // their own. Until a sender has proven to be one or the other, both keys are tried.
    Reader head(packet);
    head.skip(8);
    const auto sender = head.be<std::uint32_t>();
    if (m_otherFrom == sender) {
        if (onOther) onOther(packet);
        return;
    }
    Bytes before;
    if (m_soundFrom != sender && m_pictureFrom != sender) before.assign(packet.begin(), packet.end());
    int size = int(packet.size());
    if (!m_srtp || srtp_unprotect(m_srtp, packet.data(), &size) != srtp_err_status_ok) {
        if (!before.empty() && onOther && onOther(before)) {
            m_otherFrom = sender;
        } else if (std::uint32_t round = 0; m_srtp && m_pictureFrom == sender && Clock::now() - m_pictureAt > 1s && srtp_get_stream_roc(m_srtp, sender, &round) == srtp_err_status_ok) {
            // The key goes by how often the numbers have gone round. When the network was away for more
            // than half a round, that is off by one from then on and nothing would ever open again.
            srtp_set_stream_roc(m_srtp, sender, round + (++m_recounts & 1));
        }
        return;
    }
    const View opened = packet.first(std::size_t(size));
    if (m_met.size() < 8 && m_met.insert(sender).second) {
        // What it is, should it turn out to be neither sound nor a picture.
        Reader shape(opened);
        const auto first = shape.u8(), second = shape.u8();
        shape.skip(10 + (first & 0x0f) * 4);
        const int added = first & 0x10 ? shape.be<std::uint16_t>() : 0;
        qCInfo(bundleLog) << "a sender: type" << (second & 0x7f) << "| extension" << Qt::hex << added << Qt::dec << "| bytes" << size;
    }
    if (m_pictureFrom == sender || Pictures::isOne(opened)) {
        m_pictureFrom = sender;
        m_pictureAt = Clock::now();
        if (std::exchange(m_recounts, 0)) srtp_set_stream_roc(m_srtp, sender, 0); // back to counting by itself
        if (onPicture) onPicture(opened);
        return;
    }
    m_soundFrom = sender;
    ++m_sounds;
    if (!m_layout) {
        // The rig was asked for more than two channels and has not said how it sends them.
        const auto now = Clock::now();
        if (m_firstSound == Clock::time_point{}) m_firstSound = now;
        if (now - m_firstSound < 2s) return;
        setLayout({});
    }
    Reader r(opened);
    const auto b0 = r.u8();
    const int type = r.u8() & 0x7f;
    const auto sequence = r.be<std::uint16_t>();
    const auto timestamp = r.be<std::uint32_t>();
    r.skip(4 + (b0 & 0x0f) * 4);
    if (b0 & 0x10) {
        r.skip(2);
        r.skip(r.be<std::uint16_t>() * 4u);
    }
    View payload = r.rest();
    if (!r.ok() || payload.empty()) return;
    if (b0 & 0x20) payload = payload.first(payload.size() - std::min<std::size_t>(payload.back(), payload.size()));
    if (m_lastSound && std::uint16_t(sequence - m_lastSound->first) == 1) if (const auto step = timestamp - m_lastSound->second; step >= 120 && step <= 5760) m_step = step;
    m_lastSound = {sequence, timestamp};

    std::scoped_lock hold(m_audioLock);
    if (!m_audio || payload.empty()) return;
    if (type != 63) {
        m_audio->push(sequence, payload);
        return;
    }
    // Redundant sound (RFC 2198): copies of the packets before, then this one. A copy stands in for
    // a packet that was lost; the player leaves out what it already has.
    struct Copy {
        std::uint32_t back;
        std::size_t size;
    };
    std::vector<Copy> copies;
    Reader red(payload);
    while (true) {
        const auto first = red.u8();
        if (!red.ok()) return;
        if (!(first & 0x80)) break;
        const auto a = red.u8(), b = red.u8(), c = red.u8();
        copies.push_back({std::uint32_t(a) << 6 | b >> 2, std::size_t(b & 3) << 8 | c});
    }
    for (const auto& copy : copies) {
        const View old = red.bytes(copy.size);
        if (!red.ok()) return;
        if (const auto back = copy.back / m_step; back && !old.empty()) m_audio->push(std::uint16_t(sequence - back), old);
    }
    if (red.left()) m_audio->push(sequence, red.rest());
}

} // namespace kumori
