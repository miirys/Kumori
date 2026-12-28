#pragma once

#include "core/Http.h"

#include <QList>
#include <QString>

#include <optional>

// Decisions made between pressing Play and asking for a rig. No network and no interface here,
// so all of it is covered by tests.
namespace kumori {

enum class Transport { WebRtc, Nvst };

// Who Kumori says it is. GeForce NOW keeps a list of stream sizes for each kind of client.
enum class Route {
    Web,    // the browser client: WebRTC
    Native, // the PC app: RTSPS and SRTP, up to 4K, high frame rates, 10 bit
};

inline Transport transportOf(Route r) { return r == Route::Native ? Transport::Nvst : Transport::WebRtc; }
QString routeName(Route r);
std::optional<Route> routeNamed(const QString& name);

struct Mode {
    int width = 0, height = 0, fps = 0;
    bool operator==(const Mode&) const = default;
    bool valid() const { return width > 0 && height > 0 && fps > 0; }
};

// "4K at 120 fps", "1440p at 60 fps". Ultrawide pictures are named by their size.
QString modeName(const Mode& m);
QString linesName(int height);
// "4080h / L40S" is what the service calls it. People know it as an RTX 4080.
QString rigName(const QString& gpu);

struct Identity {
    QString userAgent, clientType, streamer, deviceMake, deviceOs, deviceType, deviceModel, platformName;
    static Identity of(Route r);
    static QString clientVersion();
};

enum class Refusal {
    Account, // asking another way will not help
    Mode,    // the size or rate was turned down
    Server,  // NVIDIA's side: another server or a smaller stream often works
    Other,
};
Refusal classify(int statusCode, int http, const QString& detail);
// The region is full or in trouble, so another one is worth asking for the same picture.
inline bool elsewhere(Refusal r, int statusCode) { return r == Refusal::Server || statusCode == 51 || statusCode == 54 || statusCode == 55 || (statusCode >= 58 && statusCode <= 60); }
inline bool stepsDown(Refusal r) { return r == Refusal::Mode || r == Refusal::Server; }

namespace ladder {
// What to ask the PC client for, best first: the chosen mode, the same size at lower rates, then
// smaller sizes of the same shape. Every size is tried at 60 before going smaller, because the
// service refuses a rate with the codes it uses for a size.
QList<Mode> native(const Mode& ask);
// The browser client is held to 1440p. 1080p at 60 is always last: every membership takes it.
QList<Mode> web(const Mode& ask);
}

// The balanced bitrate for a mode, unless the player set one.
int bitrateKbps(const Mode& m, int chosenMbps);

// What the rig is told about DLSS in place of the game's own settings, in NVIDIA's numbers: a model
// is 0 for the game's, 1 for the recommended one and from 2 on Preset A, B and so on.
struct DlssOverrides {
    int srModel = 0, srMode = 0, rrModel = 0, fgModel = 0, fgMultiplier = 0;
    int srScale = 100; // how much of the picture's size the game draws, for a mode of one's own
    bool operator==(const DlssOverrides&) const = default;
    bool isDefault() const { return srModel == 0 && rrModel == 0 && fgModel == 0; }
    QJsonObject json() const;
};

struct LaunchRequest {
    QString appId;
    Mode mode;
    QString title;
    bool accountLinked = true; // the game is in the library on its store; unowned games must say false
    Route route = Route::Web;
    DlssOverrides dlss;
    int audioChannels = 2;
    bool reflex = true;
    bool saveSettings = true; // keep what is changed in the game's own graphics settings
    bool finerHud = false; // a clearer HUD, which only the native connection can carry
    bool hdr = false;
    bool tenBit = false;
    // The player is holding a controller: launchers open their controller view. Without one the
    // game starts for mouse and keyboard.
    bool gamepad = false;
    int controllers = 0; // bitmap of connected pads
};

QJsonObject sessionBody(const LaunchRequest& r, const QString& deviceId, bool claim);

// How long the parts of a WebRTC launch may take. One wait, not several that fight each other: a
// rig can take over a minute to start a game, and the server drops a peer it gave up on for good.
struct SignalingPolicy {
    int preOfferMs = 80000;
    int firstPictureMs = 30000;
    int maxSignIns = 3;
    int pauseMs = 1000;
};

// The plain reason for a session service status code, with the number kept where it helps.
QString sessionMessage(int code, int http, const QString& unified);

// The RTSPS endpoints a session lists, best first, exactly as the rig gave them.
QStringList nativeEndpoints(const J& connections, const QString& fallbackHost);

} // namespace kumori
