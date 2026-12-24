#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVector>

#include <optional>

namespace kumori {

// A loose view over JSON, for services whose answers change shape between versions. Reading a
// key that is not there gives an empty view, never an error.
class J {
public:
    J() = default;
    J(const QJsonValue& v) : m_v(v.isNull() ? QJsonValue(QJsonValue::Undefined) : v) {}
    static J parse(const QByteArray& bytes)
    {
        // QJsonDocument only takes objects and arrays. A bare value is wrapped first.
        QJsonParseError e;
        const auto d = QJsonDocument::fromJson(bytes, &e);
        if (e.error != QJsonParseError::NoError) return {};
        return d.isArray() ? J(QJsonValue(d.array())) : J(QJsonValue(d.object()));
    }

    J operator[](const QString& key) const { return m_v.isObject() ? J(m_v.toObject().value(key)) : J(); }
    J operator[](const char* key) const { return (*this)[QString::fromLatin1(key)]; }
    J at(int i) const { return m_v.isArray() && i >= 0 && i < m_v.toArray().size() ? J(m_v.toArray().at(i)) : J(); }

    bool exists() const { return !m_v.isUndefined(); }
    bool isObject() const { return m_v.isObject(); }
    bool isArray() const { return m_v.isArray(); }
    bool isString() const { return m_v.isString(); }
    bool isNumber() const { return m_v.isDouble(); }
    const QJsonValue& raw() const { return m_v; }

    QVector<J> array() const
    {
        QVector<J> out;
        const auto a = m_v.toArray();
        out.reserve(a.size());
        for (const auto& v : a) out.push_back(J(v));
        return out;
    }

    // A string, or a number written out. Empty when missing, empty or "null".
    QString string() const
    {
        if (m_v.isString()) {
            const QString s = m_v.toString();
            return s == u"null" ? QString() : s;
        }
        if (m_v.isDouble()) {
            const double d = m_v.toDouble();
            const auto i = static_cast<qint64>(d);
            return static_cast<double>(i) == d ? QString::number(m_v.toInteger()) : QString::number(d);
        }
        return {};
    }

    std::optional<qint64> integer() const
    {
        if (m_v.isDouble()) return static_cast<qint64>(m_v.toDouble());
        if (m_v.isString()) {
            bool ok = false;
            const auto v = m_v.toString().toLongLong(&ok);
            if (ok) return v;
        }
        return std::nullopt;
    }

    std::optional<double> number() const
    {
        if (m_v.isDouble()) return m_v.toDouble();
        if (m_v.isString()) {
            bool ok = false;
            const auto v = m_v.toString().toDouble(&ok);
            if (ok) return v;
        }
        return std::nullopt;
    }

    std::optional<bool> boolean() const { return m_v.isBool() ? std::optional(m_v.toBool()) : std::nullopt; }
    bool isTrue() const { return m_v.isBool() && m_v.toBool(); }

    // The first entry when this is a list of strings, or the string itself.
    QString firstString() const
    {
        const QString s = string();
        return s.isEmpty() ? at(0).string() : s;
    }

private:
    QJsonValue m_v{QJsonValue::Undefined};
};

} // namespace kumori
