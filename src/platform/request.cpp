#include "../rt.hpp"
#include "http.hpp"
#include <QNetworkProxy>
#include <cstring>
#include <memory>

namespace e::rt::request {
namespace {
using Callback = void (*)();
constexpr int limit = 64 * 1024 * 1024;
bool headerName(const QByteArray &key) {
    if (key.isEmpty() || key.size() > 256)
        return false;
    for (auto ch : key) {
        if ((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'))
            continue;
        if (!ch || !std::strchr("!#$%&'*+-.^_`|~", ch))
            return false;
    }
    return true;
}
bool writableHeader(const QByteArray &key, const QByteArray &value) {
    // The transport owns framing and the session never forwards browser state.
    static const QSet<QByteArray> reserved{
        "host",   "content-length", "connection",    "transfer-encoding", "te",     "trailer",   "upgrade",
        "cookie", "cookie2",        "authorization", "accept-encoding",   "expect", "keep-alive"};
    if (!headerName(key) || reserved.contains(key) || key.startsWith("proxy-"))
        return false;
    for (uchar ch : value)
        if ((ch < 32 && ch != '\t') || ch == 127)
            return false;
    return true;
}
struct Session : std::enable_shared_from_this<Session> {
    QPointer<QNetworkAccessManager> manager;
    QPointer<QNetworkReply> reply;
    QPointer<QNetworkReply> notifying;
    QNetworkRequest request;
    QMap<QByteArray, QByteArray> sent, received;
    QByteArray method, body, rawHeaders, reason;
    QString error;
    int stage = 0, status = 0, headerBytes = 0;
    Callback callback = nullptr;
    bool async = false;
    ~Session() {
        if (manager)
            manager->deleteLater();
    }
    bool fail(const QString &why) {
        error = why;
        return false;
    }
    void advance(int next) {
        if (stage == next)
            return;
        stage = next;
        if (callback) {
            QScopedValueRollback<QPointer<QNetworkReply>> guard(notifying, reply);
            callback();
        }
    }
    void clear() {
        auto *old = reply.data();
        reply.clear();
        if (old) {
            if (old->isRunning())
                old->abort();
            old->deleteLater();
        }
        stage = status = headerBytes = 0;
        sent.clear();
        received.clear();
        body.clear();
        rawHeaders.clear();
        reason.clear();
        error.clear();
    }
    bool open(const QByteArray &verb, Object *address, bool background) {
        clear();
        method = verb.toUpper();
        if (method != "GET" && method != "HEAD" && method != "POST" && method != "PUT" &&
            method != "PROPFIND")
            return fail("不支持此 HTTP 方法");
        const QUrl url(str(address), QUrl::StrictMode);
        if (bytes(address).contains('\0') || !http::allowed(url))
            return fail("需要不含账号的 HTTP 或 HTTPS 地址");
        request = QNetworkRequest(url.adjusted(QUrl::RemoveFragment));
        http::prepare(request);
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                             QNetworkRequest::SameOriginRedirectPolicy);
        request.setMaximumRedirectsAllowed(5);
        request.setRawHeader("Accept-Encoding", "identity");
        async = background;
        advance(1);
        return true;
    }
    bool header(QByteArray key, QByteArray value) {
        if (reply)
            return false;
        if (stage != 1)
            return fail("请先打开请求，并在发送前指定请求头");
        key = key.toLower();
        if (!writableHeader(key, value))
            return fail("请求头名称或内容无效，或由传输层管理");
        if (key.size() + qint64(value.size()) + 4 > 65536 - headerBytes)
            return fail("请求头超过 64 KiB");
        headerBytes += key.size() + value.size() + 4;
        if (key == "content-type")
            sent.remove(key);
        if (sent.contains(key))
            sent[key] += ", ";
        sent[key] += value.trimmed();
        return true;
    }
    void metadata(QNetworkReply *current) {
        if (current != reply || stage >= 2)
            return;
        int code = current->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!code || (code >= 300 && code < 400 && !current->isFinished()))
            return;
        status = code;
        reason = current->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toByteArray();
        for (const auto &pair : current->rawHeaderPairs()) {
            const auto key = pair.first.toLower();
            if (key == "set-cookie" || key == "set-cookie2")
                continue;
            rawHeaders += pair.first + ": " + pair.second + "\r\n";
            if (received.contains(key))
                received[key] += ", ";
            received[key] += pair.second;
        }
        advance(2);
    }
    void receive(QNetworkReply *current) {
        metadata(current);
        if (reply != current || stage < 2 || !current->isOpen())
            return;
        const auto chunk = current->readAll();
        if (chunk.isEmpty())
            return;
        if (chunk.size() > limit - body.size()) {
            fail("响应正文超过 64 MiB");
            if (current->isRunning())
                current->abort();
            return;
        }
        body += chunk;
        advance(3);
    }
    void finish(QNetworkReply *current) {
        if (reply != current)
            return;
        receive(current);
        // A notification is allowed to cancel the job or start a new one.
        if (reply != current)
            return;
        // Qt also reports HTTP status codes as errors. Keep an intact error
        // response, but never publish a truncated body as a complete document.
        const auto code = current->error();
        const bool httpError =
            status >= 400 &&
            ((code >= QNetworkReply::ContentAccessDenied && code <= QNetworkReply::UnknownContentError) ||
             (code >= QNetworkReply::InternalServerError && code <= QNetworkReply::UnknownServerError));
        if (error.isEmpty() && code != QNetworkReply::NoError && !httpError)
            error = current->errorString();
        if (!error.isEmpty()) {
            status = 0;
            reason.clear();
            received.clear();
            rawHeaders.clear();
            body.clear();
        }
        reply.clear();
        current->deleteLater();
        advance(4);
    }
    bool wait(int timeout) {
        if (!reply || timeout == 0)
            return stage == 4;
        // A callback cannot wait for the signal it is currently handling.
        if (notifying == reply)
            return false;
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply, &QObject::destroyed, &loop, &QEventLoop::quit);
        if (timeout > 0)
            QTimer::singleShot(timeout, &loop, &QEventLoop::quit);
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        return stage == 4;
    }
    bool send(const QByteArray &data) {
        if (reply)
            return false;
        if (stage != 1)
            return fail("请求未打开或已经发送");
        if (!error.isEmpty())
            return false;
        if (data.size() > limit)
            return fail("请求正文超过 64 MiB");
        if (!manager) {
            auto *app = QCoreApplication::instance();
            manager =
                new QNetworkAccessManager(app && app->thread() == QThread::currentThread() ? app : nullptr);
            manager->setProxy(QNetworkProxy::NoProxy);
        }
        for (auto i = sent.cbegin(); i != sent.cend(); ++i)
            request.setRawHeader(i.key(), i.value());
        if (!data.isEmpty() && !sent.contains("content-type"))
            request.setRawHeader("Content-Type", "text/plain;charset=UTF-8");
        if (method == "GET")
            reply = manager->get(request);
        else if (method == "HEAD")
            reply = manager->head(request);
        else if (method == "PUT")
            reply = manager->put(request, data);
        else if (method == "POST")
            reply = manager->post(request, data);
        else
            reply = manager->sendCustomRequest(request, method, data);
        if (!reply)
            return fail("未能创建 HTTP 请求");
        // An outstanding reply must not keep its owner (or the E class) alive.
        auto weak = weak_from_this();
        auto *current = reply.data();
        current->setReadBufferSize(64 * 1024);
        QObject::connect(current, &QNetworkReply::metaDataChanged, current, [weak, current] {
            if (auto job = weak.lock())
                job->metadata(current);
        });
        QObject::connect(current, &QNetworkReply::readyRead, current, [weak, current] {
            if (auto job = weak.lock())
                job->receive(current);
        });
        QObject::connect(current, &QNetworkReply::finished, current, [weak, current] {
            if (auto job = weak.lock())
                job->finish(current);
        });
        QTimer::singleShot(30000, current, [weak, current] {
            auto job = weak.lock();
            if (!job || job->reply != current || !current->isRunning())
                return;
            job->fail("HTTP 请求超时");
            current->abort();
        });
        if (current->isFinished())
            finish(current);
        if (async)
            return true;
        if (reply == current)
            wait(-1);
        return stage == 4 && error.isEmpty();
    }
};

struct Handle final : NativeObject {
    std::shared_ptr<Session> request = std::make_shared<Session>();
    Handle *clone() const override { return new Handle(*this); }
};
std::shared_ptr<Session> state(Object *handle) {
    return static_cast<Handle *>(handle)->request;
}
} // namespace

extern "C" {
Object *e_request_new() {
    return new Handle;
}
i32 e_request_open(Object *handle, Object *verb, Object *address, i32 async) {
    return state(handle)->open(bytes(verb), address, async != 0);
}
i32 e_request_header(Object *handle, Object *name, Object *value) {
    return state(handle)->header(bytes(name), bytes(value));
}
i32 e_request_send(Object *handle, Object *data) {
    return state(handle)->send(bytes(data));
}
void e_request_abort(Object *handle) {
    const auto job = state(handle);
    bool notify = job->reply != nullptr;
    job->clear();
    if (notify && job->callback)
        job->callback();
}
void e_request_callback(Object *handle, Callback callback) {
    state(handle)->callback = callback;
}
i32 e_request_stage(Object *handle) {
    return state(handle)->stage;
}
i32 e_request_status(Object *handle) {
    return state(handle)->status;
}
Object *e_request_reason(Object *handle) {
    return text(QString::fromLatin1(state(handle)->reason));
}
Object *e_request_headers(Object *handle, Object *name) {
    const auto job = state(handle);
    const auto key = bytes(name).toLower();
    return text(QString::fromLatin1(key.isEmpty() ? job->rawHeaders : job->received.value(key)));
}
Object *e_request_body(Object *handle) {
    return new Text(state(handle)->body);
}
Object *e_request_error(Object *handle) {
    return text(state(handle)->error);
}
i32 e_request_wait(Object *handle, i32 timeout) {
    return state(handle)->wait(timeout);
}
}
} // namespace e::rt::request
