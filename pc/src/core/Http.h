#pragma once

#include "core/Json.h"

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>

#include <QCoroTask>

#include <stdexcept>

class QNetworkAccessManager;

namespace kumori {

// A failure with words fit for the screen. `code` is the HTTP status, or 0 when nothing answered.
class ApiError : public std::exception {
public:
    explicit ApiError(QString message, int code = 0) : m_message(std::move(message)), m_utf8(m_message.toUtf8()), m_code(code) {}
    const char* what() const noexcept override { return m_utf8.constData(); }
    const QString& message() const { return m_message; }
    int code() const { return m_code; }

private:
    QString m_message;
    QByteArray m_utf8;
    int m_code;
};

// The network itself failed: no answer, a dropped connection, a timeout.
class NetworkError : public ApiError {
public:
    NetworkError(QString message, bool passing) : ApiError(std::move(message), 0), m_passing(passing) {}
    // Often gone a moment later. A timeout is not: it has already taken its time.
    bool passing() const { return m_passing; }

private:
    bool m_passing;
};

struct HttpRequest {
    QString url;
    QByteArray method = "GET";
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray body;
    int timeoutMs = 20000;

    HttpRequest& header(const char* name, const QString& value)
    {
        const QByteArray key(name);
        for (auto& h : headers) {
            if (h.first.compare(key, Qt::CaseInsensitive) == 0) {
                h.second = value.toUtf8();
                return *this;
            }
        }
        headers.append({key, value.toUtf8()});
        return *this;
    }
};

struct HttpAnswer {
    int code = 0;
    J json;
};

namespace http {

QNetworkAccessManager* manager();

// Sends a request and gives back the status with the decoded body, whatever the status is.
QCoro::Task<HttpAnswer> send(HttpRequest request);
// Like `send`, but anything other than a 2xx answer is an error.
QCoro::Task<J> json(HttpRequest request);
// `json` for a request that changes nothing: asked once more when the connection dropped or the
// server stumbled. Never for one that starts, claims or ends a session.
QCoro::Task<J> read(HttpRequest request);

QByteArray form(const QList<QPair<QString, QString>>& fields);
QString escape(const QString& value);

} // namespace http
} // namespace kumori
