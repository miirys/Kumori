#include "gfn/Launch.h"

#include <QRegularExpression>
#include <QSet>
#include <QTimeZone>
#include <QUuid>

#include <algorithm>
#include <cmath>

namespace kumori {

using namespace Qt::StringLiterals;

QString routeName(Route r) { return r == Route::Native ? u"native"_s : u"web"_s; }

std::optional<Route> routeNamed(const QString& name)
{
    if (name == u"native") return Route::Native;
    if (name == u"web") return Route::Web;
    return std::nullopt;
}

QString linesName(int height) { return height >= 2160 ? u"4K"_s : u"%1p"_s.arg(height); }

QString modeName(const Mode& m)
{
    const bool sixteenNine = std::abs(m.width * 9 - m.height * 16) <= 32;
    return u"%1 at %2 fps"_s.arg(sixteenNine ? linesName(m.height) : u"%1 \u00D7 %2"_s.arg(m.width).arg(m.height)).arg(m.fps);
}

QString Identity::clientVersion() { return u"2.0.88.129"_s; }

QString rigName(const QString& gpu)
{
    // The card's own number comes first, whatever else the service says about the server it is in.
    static const QRegularExpression card(u"(?<!\\d)([2-9]0[5-9]0)(?!\\d)"_s);
    if (const auto m = card.match(gpu); m.hasMatch()) return u"RTX "_s + m.captured(1);
    // Server cards without one, by what NVIDIA sells them as.
    static const std::pair<QStringView, QStringView> servers[] = {{u"L40", u"RTX 4080"}, {u"A10", u"RTX 3080"}, {u"T10", u"RTX 2080"}};
    for (const auto& [server, name] : servers) if (gpu.contains(server, Qt::CaseInsensitive)) return name.toString();
    return QString(gpu).replace(u'_', u' ').simplified();
}

Identity Identity::of(Route r)
{
    if (r == Route::Native) {
        return {u"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/128.0.0.0 Safari/537.36 NVIDIACEFClient/HEAD/debb5919f6 GFN-PC/2.0.88.129"_s,
                u"NATIVE"_s, u"NVIDIA-CLASSIC"_s, u"UNKNOWN"_s, u"WINDOWS"_s, u"DESKTOP"_s, u"UNKNOWN"_s, u"windows"_s};
    }
    return {u"Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/150.0.0.0 Safari/537.36"_s,
            u"BROWSER"_s, u"WEBRTC"_s, u"UNKNOWN"_s, u"WINDOWS"_s, u"DESKTOP"_s, u"UNKNOWN"_s, u"browser"_s};
}

Refusal classify(int statusCode, int http, const QString& detail)
{
    static const QSet<int> account{7, 11, 50, 10, 13, 14, 15, 16, 17, 37, 38, 23, 24, 56, 26, 27, 28, 29, 30, 31, 32, 33, 45, 52, 53, 63, 35};
    if (account.contains(statusCode) || http == 401 || http == 403) return Refusal::Account;
    if (statusCode == 3 || statusCode == 4 || statusCode == 5 || statusCode == 8 || http >= 500 || detail.contains(u"INTERNAL"_s, Qt::CaseInsensitive)) return Refusal::Server;
    if (statusCode == 2 || statusCode == 18 || statusCode == 68) return Refusal::Mode;
    return Refusal::Other;
}

namespace ladder {

// The same shape at other heights. Widths are even, and the common odd shapes land on the sizes
// monitors really have (3440 by 1440, 2560 by 1080).
static int widthFor(const Mode& ask, int height)
{
    const double shape = double(ask.width) / ask.height;
    if (std::abs(shape - 16.0 / 9) < 0.02) return height * 16 / 9;
    if (shape > 2.3 && shape < 2.45) return height == 1080 ? 2560 : height == 1440 ? 3440 : height == 1600 ? 3840 : int(std::lround(height * shape / 8)) * 8;
    return int(std::lround(height * shape / 8)) * 8;
}

static void add(QList<Mode>& out, const Mode& m)
{
    if (!out.contains(m)) out << m;
}

static QList<int> rates(int fps)
{
    QList<int> out{fps};
    for (int r : {360, 240, 120, 60}) {
        if (r < fps) out << r;
    }
    return out;
}

QList<Mode> native(const Mode& ask)
{
    QList<Mode> out;
    for (int f : rates(ask.fps)) add(out, {ask.width, ask.height, f});
    for (int h : {2160, 1440, 1080}) {
        if (h >= ask.height) continue;
        for (int f : rates(ask.fps)) add(out, {widthFor(ask, h), h, f});
    }
    return out;
}

QList<Mode> web(const Mode& ask)
{
    QList<Mode> out;
    const int fps = std::min(ask.fps, 120);
    for (int h : {1440, 1080}) {
        if (h > ask.height) continue;
        for (int f : rates(fps)) {
            if (f <= 120) add(out, {widthFor(ask, h), h, f});
        }
    }
    if (ask.height < 1080) {
        for (int f : rates(fps)) add(out, {ask.width, ask.height, f});
    }
    if (ask.height >= 1080) add(out, {1920, 1080, 60});
    return out;
}

} // namespace ladder

int bitrateKbps(const Mode& m, int chosenMbps)
{
    if (chosenMbps > 0) return chosenMbps * 1000;
    if (m.height >= 2160) return m.fps > 60 ? 75000 : 50000;
    if (m.height >= 1440) return m.fps > 120 ? 60000 : m.fps > 60 ? 45000 : 30000;
    return m.fps > 120 ? 45000 : m.fps > 60 ? 30000 : 20000;
}

QJsonObject DlssOverrides::json() const
{
    // A model left to the game leaves its mode to the game as well.
    const int mode = srModel == 0 ? 0 : srMode;
    const int scale = mode == 1 ? 50 : mode == 2 ? 58 : mode == 3 ? 67 : mode == 4 ? 33 : mode == 6 ? std::clamp(srScale, 33, 100) : 100;
    const bool dynamic = fgModel != 0 && fgMultiplier >= 3 && fgMultiplier <= 6;
    return {{u"srMode"_s, mode}, {u"srModel"_s, srModel}, {u"srScale"_s, scale}, {u"rrModel"_s, rrModel}, {u"fgMode"_s, dynamic ? 1 : 0}, {u"fgModel"_s, fgModel}, {u"fgMultiplier"_s, dynamic ? fgMultiplier : 0}};
}

static QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

QJsonObject sessionBody(const LaunchRequest& r, const QString& deviceId, bool claim)
{
    const bool native = r.route == Route::Native;
    const auto null = QJsonValue(QJsonValue::Null);
    const QJsonObject luminance{{u"desiredContentMaxLuminance"_s, 0}, {u"desiredContentMinLuminance"_s, 0}, {u"desiredContentMaxFrameAverageLuminance"_s, 0}};
    const QJsonObject monitor{
        {u"monitorId"_s, 0}, {u"positionX"_s, 0}, {u"positionY"_s, 0},
        {u"widthInPixels"_s, r.mode.width}, {u"heightInPixels"_s, r.mode.height}, {u"framesPerSecond"_s, r.mode.fps},
        {u"sdrHdrMode"_s, r.hdr ? 1 : 0}, {u"displayData"_s, native && !r.hdr ? null : QJsonValue(luminance)}, {u"hdr10PlusGamingData"_s, null}, {u"dpi"_s, 100},
    };
    QJsonObject features{
        {u"reflex"_s, r.reflex && r.mode.fps >= 120},
        // The service writes 8 and 10 bit as 0 and 1.
        {u"bitDepth"_s, r.tenBit || r.hdr ? 1 : 0},
        {u"cloudGsync"_s, false}, {u"enabledL4S"_s, false}, {u"trueHdr"_s, false}, {u"supportedHidDevices"_s, 0}, {u"profile"_s, 0},
        {u"fallbackToLogicalResolution"_s, false}, {u"chromaFormat"_s, 0}, {u"prefilterMode"_s, 0}, {u"prefilterSharpness"_s, 0},
        {u"prefilterNoiseReduction"_s, 0}, {u"hudStreamingMode"_s, native && r.finerHud ? 1 : 0},
    };
    if (!native) {
        features[u"mouseMovementFlags"_s] = 0;
        features[u"hidDevices"_s] = null;
        features[u"sdrColorSpace"_s] = 2;
        features[u"hdrColorSpace"_s] = 0;
    }
    // Only a new session carries these. One that is picked up keeps what it was started with.
    if (!claim && !r.dlss.isDefault()) features[u"dlssOverrides"_s] = r.dlss.json();

    const int audioFormat = !native ? 0 : r.audioChannels == 8 ? 3 : r.audioChannels == 6 ? 2 : 0;
    const QString channels = QString::number(native ? r.audioChannels : 2);
    QJsonArray meta;
    const auto put = [&](const QString& k, const QString& v) { meta.append(QJsonObject{{u"key"_s, k}, {u"value"_s, v}}); };
    put(u"SubSessionId"_s, newId());
    put(u"wssignaling"_s, u"1"_s);
    if (!native) put(u"GSStreamerType"_s, u"WebRTC"_s);
    put(u"networkType"_s, u"Unknown"_s);
    put(u"ClientImeSupport"_s, u"0"_s);
    put(u"clientPhysicalResolution"_s, u"{\"horizontalPixels\":%1,\"verticalPixels\":%2}"_s.arg(r.mode.width).arg(r.mode.height));
    put(u"surroundAudioInfo"_s, channels);

    QJsonObject body{
        {u"appId"_s, r.appId.toLongLong()},
        {u"internalTitle"_s, claim || r.title.isEmpty() ? null : QJsonValue(r.title)},
        {u"availableSupportedControllers"_s, r.gamepad || r.controllers ? QJsonArray{2} : QJsonArray{}},
        {u"networkTestSessionId"_s, null}, {u"parentSessionId"_s, null},
        {u"clientIdentification"_s, u"GFN-PC"_s}, {u"deviceHashId"_s, claim ? newId() : deviceId}, {u"clientVersion"_s, u"30.0"_s},
        // Text for the native client, a number for the browser one.
        {u"streamerVersion"_s, native ? QJsonValue(u"14"_s) : QJsonValue(1)}, {u"sdkVersion"_s, native ? u"2.0"_s : u"1.0"_s},
        {u"enhancedStreamMode"_s, native ? 0 : 1}, {u"secureRTSPSupported"_s, native},
        {u"clientPlatformName"_s, native ? u"windows"_s : u"browser"_s},
        {u"clientRequestMonitorSettings"_s, QJsonArray{monitor}},
        {u"useOps"_s, true}, {u"audioMode"_s, 2}, {u"metaData"_s, meta}, {u"sdrHdrMode"_s, r.hdr ? 1 : 0},
        {u"clientDisplayHdrCapabilities"_s, null}, {u"surroundAudioInfo"_s, 0},
        {u"remoteControllersBitmap"_s, r.controllers},
        {u"clientTimezoneOffset"_s, QDateTime::currentDateTime().offsetFromUtc() * 1000},
        {u"appLaunchMode"_s, r.gamepad ? 2 : 1},
        {u"partnerCustomData"_s, u""_s}, {u"accountLinked"_s, claim ? true : r.accountLinked},
        {u"enablePersistingInGameSettings"_s, r.saveSettings}, {u"userAge"_s, 26},
        {u"requestedStreamingFeatures"_s, features},
    };
    if (r.gamepad) body[u"preferredController"_s] = 2;
    if (native) {
        body[u"transport"_s] = null;
        body[u"requestedAudioFormat"_s] = audioFormat;
    }
    return body;
}

QString sessionMessage(int code, int http, const QString& unified)
{
    switch (code) {
    case 2: return u"GeForce NOW refused the request. Try again."_s;
    case 7: case 11: case 50: return u"Another game is already running on your account. Resume it or end it first."_s;
    case 10: return u"GeForce NOW is getting too many requests. Wait a moment and try again."_s;
    case 13: return u"You\u2019ve used all the playtime in your membership."_s;
    case 14: case 15: case 16: case 17: case 37: case 38: return u"Your sign-in has expired. Sign in again to continue."_s;
    case 18: case 68: return u"GeForce NOW says your membership doesn\u2019t include this."_s; // the player knows more, see plan::refused
    case 19: case 20: case 42: return u"This game isn\u2019t available to stream right now."_s;
    case 23: return u"Accept GeForce NOW\u2019s terms on nvidia.com first, then try again."_s;
    case 24: case 56: return u"GeForce NOW is under maintenance. Try again later."_s;
    case 25: case 48: return u"GeForce NOW isn\u2019t available right now. Try again later."_s;
    case 26: case 27: case 28: return u"Steam needs you to sign in again. Launch the game once on another device to fix it."_s;
    case 29: return u"Your Steam profile is private, so your games can\u2019t be checked. Make your game details public on Steam and try again."_s;
    case 30: case 31: case 32: case 33: case 45: case 52: case 53: case 63: return u"GeForce NOW isn\u2019t available in your region."_s;
    case 34: return u"This session can\u2019t be resumed right now."_s;
    case 35: return u"Verify your email address with NVIDIA first."_s;
    case 41: return u"This game is being updated. Try again in a few minutes."_s;
    case 46: return u"The session was taken over by another device."_s;
    case 49: return u"The session expired."_s;
    case 51: case 58: case 59: case 60: return u"All rigs nearby are busy. Try again in a moment."_s;
    case 54: case 55: return u"GeForce NOW has paused new sessions in your region. Try again later."_s;
    case 62: return u"The queue is full right now. Try again later."_s;
    case 79: return u"The queue moved on because an ad wasn\u2019t watched in time. Start the game again to rejoin it."_s;
    case 80: return u"You left the queue while an ad was playing."_s;
    case 69: return u"You left the queue."_s;
    default: break;
    }
    if (http == 401) return u"Your sign-in has expired. Sign in again to continue."_s;
    // The raw number stays visible. It is what NVIDIA's support and the forums go by.
    QString ref = unified == u"0" ? QString() : unified;
    if (ref.isEmpty() && code > 0) ref = QString::number(code);
    if (ref.isEmpty() && http > 0) ref = QString::number(http);
    const QString what = http == 403 ? u"GeForce NOW refused the request."_s : u"GeForce NOW couldn\u2019t start the game."_s;
    return ref.isEmpty() ? what : what + u" Error %1."_s.arg(ref);
}

QStringList nativeEndpoints(const J& connections, const QString& fallbackHost)
{
    // Three grades: a full address the rig wrote out, then entries tagged as control on the usual
    // port, then the rest. The caller tries them in this order until one answers.
    QStringList exact, likely, possible;
    for (const auto& c : connections.array()) {
        const QString path = c["resourcePath"].string().trimmed();
        if (path.startsWith(u"rtsps://"_s, Qt::CaseInsensitive) || path.startsWith(u"rtsp://"_s, Qt::CaseInsensitive)) {
            exact << path;
            continue;
        }
        const auto port = c["port"].integer().value_or(0);
        const bool tagged = c["usage"].integer() == 16 || c["appLevelProtocol"].integer() == 6;
        if (port <= 0 || port > 65535 || (!tagged && port != 322)) continue;
        QString host = c["ip"].firstString().trimmed();
        if (host.isEmpty() || host == u"0.0.0.0") host = fallbackHost;
        if (host.isEmpty()) continue;
        (port == 322 ? likely : possible) << u"rtsps://%1:%2"_s.arg(host).arg(port);
    }
    QStringList out = exact + likely + possible;
    out.removeDuplicates();
    return out;
}

} // namespace kumori
