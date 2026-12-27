#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QVariant>
#include <QtQml/qqmlregistration.h>

#include <vector>

class QTimer;

namespace kumori {

class Settings;

// What is done to the stream's picture on its way to the screen, and the profiles that keep it.
// A profile holds any number of filters, each kind at most once, with a value for each of its
// sliders. Every change shows at once and is kept.
class Filters : public QObject {
    Q_OBJECT
    QML_ANONYMOUS
    // Every kind there is, in the order it is offered: { id, title, sliders: [{ id, title, from, to,
    // step, rest, unit }] }. `rest` is where a slider changes nothing, `start` where it is when added.
    Q_PROPERTY(QVariantList kinds READ kinds CONSTANT)
    // The filters of the profile in use: { id, title, on, values: { slider: number } }.
    Q_PROPERTY(QVariantList stack READ stack NOTIFY changed)
    // Names of the profiles, and which is in use.
    Q_PROPERTY(QStringList profiles READ profiles NOTIFY changed)
    Q_PROPERTY(int profile READ profile NOTIFY changed)
    // All of it, on or off.
    Q_PROPERTY(bool on READ on WRITE setOn NOTIFY changed)
    // Held to see the picture without any of it. Not kept.
    Q_PROPERTY(bool bare READ bare WRITE setBare NOTIFY changed)

public:
    struct Filter {
        QString id;
        bool on = true;
        QVariantMap values;
    };
    struct Profile {
        QString name;
        std::vector<Filter> filters;
    };

    explicit Filters(Settings* settings, QObject* parent = nullptr);
    ~Filters() override;

    QVariantList kinds() const;
    QVariantList stack() const;
    QStringList profiles() const;
    int profile() const { return m_profile; }
    bool on() const { return m_on; }
    void setOn(bool on);
    bool bare() const { return m_bare; }
    void setBare(bool bare);
    // What the picture is drawn with: nothing while off or held bare.
    std::vector<Filter> active() const;

    Q_INVOKABLE void add(const QString& id);
    Q_INVOKABLE void remove(const QString& id);
    Q_INVOKABLE void setFilterOn(const QString& id, bool on);
    Q_INVOKABLE void set(const QString& id, const QString& slider, double value);
    Q_INVOKABLE void reset(const QString& id); // back to where it was when added

    Q_INVOKABLE void pick(int profile);
    Q_INVOKABLE int create(const QString& name = {}); // empty, and in use at once
    Q_INVOKABLE void rename(int profile, const QString& name);
    Q_INVOKABLE void erase(int profile); // one always stays

    // A profile as a line of text, and back. `fromCode` adds it, puts it in use and returns its
    // name, or nothing when the text is not a profile.
    Q_INVOKABLE QString code(int profile) const;
    Q_INVOKABLE QString fromCode(const QString& text);
    // By way of the clipboard.
    Q_INVOKABLE void copy(int profile) const;
    Q_INVOKABLE QString paste();

signals:
    void changed();

private:
    Settings* m_settings;
    std::vector<Profile> m_profiles;
    int m_profile = 0;
    bool m_on = true, m_bare = false;
    QTimer* m_later;
    bool m_unwritten = false;
    Filter* find(const QString& id);
    QString unique(const QString& name, int except = -1) const;
    void keep();
    void write();
};

} // namespace kumori
