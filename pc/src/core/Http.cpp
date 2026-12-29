#include "core/Http.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

#include <QCoroNetworkReply>
#include <QCoroTimer>

#include <chrono>

namespace kumori::http {

using namespace std::chrono_literals;

QNetworkAccessManager* manager()
{
    static QNetworkAccessManager* m = [] {
        auto* made = new QNetworkAccessManager;
        // Sign-in state travels in headers. A cookie kept between accounts would mix them up.
        made->setAutoDeleteReplies(false);
        made->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
        return made;
    }();
    return m;
}

QString escape(const QString& value) { return QString::fromLatin1(QUrl::toPercentEncoding(value)); }

QByteArray form(const QList<QPair<QString, QString>>& fields)
{
    QByteArray out;
    for (const auto& [k, v] : fields) {
        if (!out.isEmpty()) out += '&';
        out += QUrl::toPercentEncoding(k) + '=' + QUrl::toPercentEncoding(v);
    }
    return out;
}

QCoro::Task<HttpAnswer> send(HttpRequest request)
{
    const QUrl url(request.url, QUrl::StrictMode);
    if (!url.isValid()) throw ApiError(QStringLiteral("Kumori was given an address it can\u2019t use."));
    QNetworkRequest r(url);
    r.setTransferTimeout(request.timeoutMs);
    r.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    r.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    r.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    for (const auto& [k, v] : request.headers) r.setRawHeader(k, v);
    std::unique_ptr<QNetworkReply> reply(manager()->sendCustomRequest(r, request.method, request.body));
    co_await reply.get();
    const int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (code == 0) {
        switch (reply->error()) {
        case QNetworkReply::RemoteHostClosedError:
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::UnknownNetworkError:
            throw NetworkError(QStringLiteral("Kumori couldn\u2019t reach NVIDIA. Check your connection and try again."), true);
        case QNetworkReply::TimeoutError:
        case QNetworkReply::OperationCanceledError:
            throw NetworkError(QStringLiteral("NVIDIA took too long to answer. Check your connection and try again."), false);
        // Most often a clock that is years off, for which every certificate is out of date.
        case QNetworkReply::SslHandshakeFailedError:
            throw NetworkError(QStringLiteral("Kumori couldn\u2019t connect to NVIDIA securely. Check this computer\u2019s date and time, then try again."), false);
        default:
            throw NetworkError(QStringLiteral("Kumori couldn\u2019t reach NVIDIA. Check your connection and try again."), false);
        }
    }
    co_return HttpAnswer{code, J::parse(reply->readAll())};
}

QCoro::Task<J> json(HttpRequest request)
{
    const auto a = co_await send(std::move(request));
    if (a.code == 401) throw ApiError(QStringLiteral("Your sign-in has expired. Sign out in Settings and sign in again."), 401);
    // By the time a 403 reaches the screen the sign-in has already been renewed.
    if (a.code == 403) throw ApiError(QStringLiteral("GeForce NOW refused the request. Try again later. (Error 403)"), 403);
    if (a.code < 200 || a.code >= 300) throw ApiError(QStringLiteral("NVIDIA\u2019s servers returned error %1. Try again in a moment.").arg(a.code), a.code);
    if (!a.json.exists()) throw ApiError(QStringLiteral("NVIDIA sent an answer Kumori couldn\u2019t read. Try again."));
    co_return a.json;
}

QCoro::Task<J> read(HttpRequest request)
{
    try {
        co_return co_await json(request);
    } catch (const NetworkError& e) {
        if (!e.passing()) throw;
    } catch (const ApiError& e) {
        if (e.code() && e.code() < 500) throw; // without one the answer was cut off on its way
    }
    co_await QCoro::sleepFor(700ms);
    co_return co_await json(std::move(request));
}

} // namespace kumori::http
