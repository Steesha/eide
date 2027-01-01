#pragma once
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>

namespace e::rt::http {
// All callers keep their own manager. Never share authentication, cookies
// or cached responses between a browser component and a download job.
inline bool allowed(const QUrl &url) {
    return url.isValid() && (url.scheme() == "http" || url.scheme() == "https") && !url.host().isEmpty() &&
           url.userInfo().isEmpty() && url.port(80) > 0;
}
inline void prepare(QNetworkRequest &request) {
    using R = QNetworkRequest;
    request.setAttribute(R::RedirectPolicyAttribute, R::ManualRedirectPolicy);
    request.setAttribute(R::CookieLoadControlAttribute, R::Manual);
    request.setAttribute(R::CookieSaveControlAttribute, R::Manual);
    request.setAttribute(R::AuthenticationReuseAttribute, R::Manual);
    request.setAttribute(R::CacheLoadControlAttribute, R::AlwaysNetwork);
    request.setAttribute(R::CacheSaveControlAttribute, false);
    request.setTransferTimeout(15000);
}
inline QNetworkReply *get(QNetworkAccessManager &network, const QUrl &url, qint64 offset = 0) {
    if (!allowed(url) || offset < 0)
        return nullptr;
    QNetworkRequest request(url.adjusted(QUrl::RemoveFragment));
    prepare(request);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::UserVerifiedRedirectPolicy);
    request.setMaximumRedirectsAllowed(5);
    request.setRawHeader("Accept-Encoding", "identity");
    if (offset)
        request.setRawHeader("Range", "bytes=" + QByteArray::number(offset) + "-");
    auto *reply = network.get(request);
    reply->setReadBufferSize(64 * 1024);
    QObject::connect(reply, &QNetworkReply::redirected, reply,
                     [reply, secure = url.scheme() == "https"](const QUrl &target) mutable {
                         const auto next = reply->url().resolved(target);
                         if (!allowed(next) || (secure && next.scheme() != "https")) {
                             reply->abort();
                             return;
                         }
                         secure = next.scheme() == "https";
                         reply->redirectAllowed();
                     });
    return reply;
}
} // namespace e::rt::http
