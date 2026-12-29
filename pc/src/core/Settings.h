#pragma once

#include "gfn/Launch.h"
#include "gfn/Models.h"

#include <QDateTime>
#include <QHash>
#include <QObject>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

namespace kumori {

// What the player chose, kept between launches.
class Settings : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("One per app")

    Q_PROPERTY(int lines READ lines WRITE setLines NOTIFY modeChanged)
    Q_PROPERTY(int fps READ fps WRITE setFps NOTIFY modeChanged)
    Q_PROPERTY(int bitrate READ bitrate WRITE setBitrate NOTIFY changed)
    Q_PROPERTY(bool reflex READ reflex WRITE setReflex NOTIFY changed)
    Q_PROPERTY(QString codec READ codec WRITE setCodec NOTIFY changed)
    Q_PROPERTY(QString region READ region WRITE setRegion NOTIFY changed)
    Q_PROPERTY(QString upscaling READ upscaling WRITE setUpscaling NOTIFY changed)
    // Has the rig send what the game draws on top, such as menus, maps and text, more clearly.
    Q_PROPERTY(bool hudSharpness READ hudSharpness WRITE setHudSharpness NOTIFY changed)
    Q_PROPERTY(bool hdr READ hdr WRITE setHdr NOTIFY changed)
    // What is changed in a game's own graphics settings is there again the next time. Without it every
    // session starts from what NVIDIA recommends.
    Q_PROPERTY(bool saveGameSettings READ saveGameSettings WRITE setSaveGameSettings NOTIFY changed)
    Q_PROPERTY(QString stats READ stats WRITE setStats NOTIFY changed)
    Q_PROPERTY(int idleMinutes READ idleMinutes WRITE setIdleMinutes NOTIFY changed)
    Q_PROPERTY(QString audioLayout READ audioLayout WRITE setAudioLayout NOTIFY changed)
    Q_PROPERTY(double mouseSpeed READ mouseSpeed WRITE setMouseSpeed NOTIFY changed)
    Q_PROPERTY(bool menuHaptics READ menuHaptics WRITE setMenuHaptics NOTIFY changed)
    Q_PROPERTY(bool keyboardGrab READ keyboardGrab WRITE setKeyboardGrab NOTIFY changed)
    Q_PROPERTY(QString dlssModel READ dlssModel WRITE setDlssModel NOTIFY changed)
    Q_PROPERTY(QString dlssQuality READ dlssQuality WRITE setDlssQuality NOTIFY changed)
    Q_PROPERTY(int dlssScale READ dlssScale WRITE setDlssScale NOTIFY changed)
    Q_PROPERTY(QString dlssRays READ dlssRays WRITE setDlssRays NOTIFY changed)
    Q_PROPERTY(QString dlssFramesModel READ dlssFramesModel WRITE setDlssFramesModel NOTIFY changed)
    Q_PROPERTY(QString dlssFrames READ dlssFrames WRITE setDlssFrames NOTIFY changed)
    Q_PROPERTY(bool fullscreen READ fullscreen WRITE setFullscreen NOTIFY changed)
    Q_PROPERTY(bool discord READ discord WRITE setDiscord NOTIFY changed)
    Q_PROPERTY(int volume READ volume WRITE setVolume NOTIFY changed)
    Q_PROPERTY(bool muteAway READ muteAway WRITE setMuteAway NOTIFY changed)
    Q_PROPERTY(QString statsCorner READ statsCorner WRITE setStatsCorner NOTIFY changed)
    Q_PROPERTY(int deadZone READ deadZone WRITE setDeadZone NOTIFY changed)
    Q_PROPERTY(int vibration READ vibration WRITE setVibration NOTIFY changed)
    // The mode the stream settings were last set to together, or none once one of them was changed.
    Q_PROPERTY(QString streamMode READ streamMode NOTIFY streamModeChanged)
    Q_PROPERTY(QStringList streamProfiles READ streamProfiles NOTIFY streamModeChanged)
    // Goes up when a game's store is changed.
    Q_PROPERTY(int storeRevision READ storeRevision NOTIFY changed)
    // "title" or "played".
    Q_PROPERTY(QString librarySort READ librarySort WRITE setLibrarySort NOTIFY changed)
    Q_PROPERTY(bool reduceMotion READ reduceMotion WRITE setReduceMotion NOTIFY changed)
    // The background takes after the game last looked at.
    Q_PROPERTY(bool dynamicBackground READ dynamicBackground WRITE setDynamicBackground NOTIFY changed)

public:
    explicit Settings(QObject* parent = nullptr);
    ~Settings() override { write(); }

    int lines() const { return value("lines", 1440).toInt(); }
    int fps() const { return value("fps", 60).toInt(); }
    int bitrate() const { return value("bitrate", 0).toInt(); }
    bool reflex() const { return value("reflex", true).toBool(); }
    // Which form of the native connection last brought no picture, and when.
    QString nativeFailedIn() const { return value("nativeFailedIn").toString(); }
    QDateTime nativeFailedAt() const { return value("nativeFailedAt").toDateTime(); }
    void setNativeFailed(const QString& route)
    {
        keep("nativeFailedIn", route);
        keep("nativeFailedAt", QDateTime::currentDateTimeUtc());
    }
    // Ten bits brought no picture. It is tried again after a week.
    bool deepFailed() const { return value("deepFailedAt").toDateTime().daysTo(QDateTime::currentDateTimeUtc()) < 7 && value("deepFailedAt").isValid(); }
    void setDeepFailed() { keep("deepFailedAt", QDateTime::currentDateTimeUtc()); }
    // Rigs in this place got nothing out of being asked by several ways, or minded it. A week later they are
    // asked again.
    bool waysUseless(const QString& zone) const
    {
        const auto at = value("waysUseless").toMap().value(zone).toDateTime();
        return at.isValid() && at.daysTo(QDateTime::currentDateTimeUtc()) < 7;
    }
    void setWaysUseless(const QString& zone)
    {
        auto all = value("waysUseless").toMap();
        all[zone] = QDateTime::currentDateTimeUtc();
        keep("waysUseless", all);
    }
    QString codec() const { return value("codec", QStringLiteral("auto")).toString(); }
    QString region() const { return value("region").toString(); }
    QString upscaling() const { return value("upscaling", QStringLiteral("enhanced")).toString(); }
    bool hudSharpness() const { return value("hudSharpness", false).toBool(); }
    bool hdr() const { return value("hdr", false).toBool(); }
    bool saveGameSettings() const { return value("saveGameSettings", true).toBool(); }
    QString stats() const { return value("stats", QStringLiteral("off")).toString(); }
    int idleMinutes() const { return value("idleMinutes", 30).toInt(); }
    QString audioLayout() const { return value("audioLayout", QStringLiteral("auto")).toString(); }
    double mouseSpeed() const { return value("mouseSpeed", 1.0).toDouble(); }
    bool menuHaptics() const { return value("menuHaptics", true).toBool(); }
    bool keyboardGrab() const { return value("keyboardGrab", false).toBool(); }
    QString dlssModel() const { return value("dlssModel", QStringLiteral("game")).toString(); }
    QString dlssQuality() const { return value("dlssQuality", QStringLiteral("game")).toString(); }
    int dlssScale() const { return value("dlssScale", 67).toInt(); }
    // Before 1.7.1 this was a switch.
    QString dlssRays() const
    {
        const QString v = value("dlssRays", QStringLiteral("game")).toString();
        return v == u"true" ? QStringLiteral("recommended") : v == u"false" ? QStringLiteral("game") : v;
    }
    // And these two were one.
    QString dlssFramesModel() const { return value("dlssFramesModel", value("dlssFrames", QStringLiteral("game")).toString() == u"game" ? QStringLiteral("game") : QStringLiteral("recommended")).toString(); }
    QString dlssFrames() const
    {
        const QString v = value("dlssFrames", QStringLiteral("game")).toString();
        return v == u"recommended" ? QStringLiteral("game") : v;
    }
    bool fullscreen() const { return value("fullscreen", true).toBool(); }
    bool discord() const { return value("showOnDiscord", true).toBool(); }
    // In hundredths, as are the next two.
    int volume() const { return value("volume", 100).toInt(); }
    bool muteAway() const { return value("muteAway", false).toBool(); }
    QString statsCorner() const { return value("statsCorner", QStringLiteral("topRight")).toString(); }
    int deadZone() const { return value("deadZone", 10).toInt(); }
    int vibration() const { return value("vibration", 100).toInt(); }
    QString librarySort() const { return value("librarySort", QStringLiteral("title")).toString(); }
    bool reduceMotion() const { return value("reduceMotion", false).toBool(); }
    bool dynamicBackground() const { return value("dynamicBackground", true).toBool(); }

    int storeRevision() const { return m_storeRevision; }

    void setLines(int v) { set("lines", v, true); }
    void setFps(int v) { set("fps", v, true); }
    void setBitrate(int v) { set("bitrate", v); }
    void setReflex(bool v) { set("reflex", v); }
    void setCodec(const QString& v) { set("codec", v); }
    void setRegion(const QString& v) { set("region", v); }
    void setUpscaling(const QString& v) { set("upscaling", v); }
    void setHudSharpness(bool v) { set("hudSharpness", v); }
    void setHdr(bool v) { set("hdr", v); }
    void setSaveGameSettings(bool v) { set("saveGameSettings", v); }
    void setStats(const QString& v) { set("stats", v); }
    void setIdleMinutes(int v) { set("idleMinutes", v); }
    void setAudioLayout(const QString& v) { set("audioLayout", v); }
    void setMouseSpeed(double v) { set("mouseSpeed", v); }
    void setMenuHaptics(bool v) { set("menuHaptics", v); }
    void setKeyboardGrab(bool v) { set("keyboardGrab", v); }
    void setDlssModel(const QString& v) { set("dlssModel", v); }
    void setDlssQuality(const QString& v);
    void setDlssScale(int v) { set("dlssScale", v); }
    void setDlssRays(const QString& v) { set("dlssRays", v); }
    void setDlssFramesModel(const QString& v);
    void setDlssFrames(const QString& v);
    void setFullscreen(bool v) { set("fullscreen", v); }
    void setLibrarySort(const QString& v) { set("librarySort", v); }
    void setDiscord(bool v) { set("showOnDiscord", v); }
    void setVolume(int v) { set("volume", v); }
    void setMuteAway(bool v) { set("muteAway", v); }
    void setStatsCorner(const QString& v) { set("statsCorner", v); }
    void setDeadZone(int v) { set("deadZone", v); }
    void setVibration(int v) { set("vibration", v); }
    void setReduceMotion(bool v) { set("reduceMotion", v); }
    void setDynamicBackground(bool v) { set("dynamicBackground", v); }

    // Every setting of the stream at once, under the name of a mode or of a profile that was saved.
    QString streamMode() const;
    QStringList streamProfiles() const { return value("streamProfiles").toMap().keys(); }
    void useStream(const QString& name, const QVariantMap& values);
    Q_INVOKABLE QVariantMap profile(const QString& name) const { return value("streamProfiles").toMap().value(name).toMap(); }
    Q_INVOKABLE void useProfile(const QString& name);
    Q_INVOKABLE void saveProfile(const QString& name);
    Q_INVOKABLE void deleteProfile(const QString& name);
    // What was set by hand before a mode was picked.
    Q_INVOKABLE bool hasCustom() const { return !value("streamCustom").toMap().isEmpty(); }
    Q_INVOKABLE void useCustom();

    // Off, compact, detailed, and round again.
    Q_INVOKABLE void cycleStats();

    // The store a game launches from: the one picked on its page, else the account's.
    const Variant* variantFor(const Game& g) const;
    Q_INVOKABLE QString storeName(const kumori::Game& g) const;
    Q_INVOKABLE QString storeShortName(const kumori::Game& g) const;
    // "Steam, also Epic Games Store".
    // Its page in the store it is played from, or nothing.
    Q_INVOKABLE QUrl storePage(const kumori::Game& g) const;
    // Why it can't be played right now, where the service says so.
    Q_INVOKABLE QString standing(const kumori::Game& g) const;
    Q_INVOKABLE QString storeLine(const kumori::Game& g) const;
    Q_INVOKABLE void cycleStore(const kumori::Game& g);

    DlssOverrides dlss() const;
    int audioChannels(int carried) const;

    // The same ids for every request this computer makes, so a session, the list and the request
    // that ends it all name the same device.
    QString stableId(const char* key);

    QVariant value(const char* key, const QVariant& fallback = {}) const { return look(QLatin1String(key), fallback); }
    void keep(const char* key, const QVariant& v)
    {
        m_fresh.remove(QLatin1String(key));
        m_store.setValue(QLatin1String(key), v);
    }

signals:
    void changed();
    void modeChanged();
    void streamModeChanged();

private:
    QVariantMap stream() const;
    void set(const char* key, const QVariant& v, bool mode = false);
    // What the player sets answers with something that moves, and the file is only safe once the disk says
    // so, which can hold that up. So it is written a moment later.
    void later(const QString& key, const QVariant& v);
    void write();
    QVariant look(const QString& key, const QVariant& fallback = {}) const;
    QSettings m_store;
    QHash<QString, QVariant> m_fresh; // not written yet
    QTimer m_later;
    int m_storeRevision = 0;
};

} // namespace kumori
