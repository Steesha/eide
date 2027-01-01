#include "../rt.hpp"
#include "http.hpp"
#include "playback.hpp"
#include <QNetworkConfigurationManager>
#include <QNetworkProxy>

namespace e::rt::internet {
namespace {
constexpr int MiB = 1024 * 1024, maxDownload = 64 * MiB;
struct Attachment {
    QString name;
    QByteArray contents;
};
struct Draft {
    QVector<Attachment> attachments;
    int size = 0;
    int remaining() const { return 8 * MiB - size; }
    bool append(QString name, QByteArray data) {
        if (name.trimmed().isEmpty() || name == "." || name == ".." || name.contains('/') ||
            name.contains('\\') || name.size() > 255 || name.toUtf8().size() > 255 ||
            attachments.size() >= 128 || data.size() > remaining())
            return false;
        for (auto ch : name)
            if (ch.category() == QChar::Other_Control)
                return false;
        size += data.size();
        attachments.append({std::move(name), std::move(data)});
        return true;
    }
};
thread_local Draft draft;
struct Response {
    int status = 0;
    QString error;
};
thread_local Response last;

QByteArray readHttp(const QUrl &url, Response &info) {
    if (!http::allowed(url)) {
        info.error = "请提供不含账号的 HTTP 或 HTTPS 文件地址";
        return {};
    }
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy::NoProxy);
    QEventLoop loop;
    auto *reply = http::get(manager, url);
    if (!reply) {
        info.error = "无法创建 HTTP 请求";
        return {};
    }
    QByteArray data;
    auto receive = [&] {
        if (!info.error.isEmpty() || !reply->isOpen())
            return;
        auto chunk = reply->readAll();
        if (chunk.size() > maxDownload - data.size()) {
            info.error = "HTTP 文件超过 64 MiB";
            if (reply->isRunning())
                reply->abort();
            return;
        }
        data += chunk;
    };
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, receive);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(30000, &loop, [&] {
        if (reply->isRunning()) {
            info.error = "HTTP 文件读取超时";
            reply->abort();
        }
    });
    if (!reply->isFinished())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    receive();
    info.status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    if (!info.error.isEmpty())
        return {};
    if (!reply->isFinished())
        info.error = "HTTP 读取被中断";
    else if (reply->error() != QNetworkReply::NoError)
        info.error = reply->errorString();
    else if (info.status < 200 || info.status >= 300)
        info.error = "HTTP 响应状态码 " + QString::number(info.status);
    else
        return data;
    return {};
}

// Each encoded word is a complete UTF-8 sequence. Keep the first line
// (including "Subject: ") and all continuation lines below 78 characters.
QByteArray subject(const QByteArray &input) {
    QByteArray result = "Subject: ";
    for (int pos = 0; pos < input.size();) {
        int end = pos + qMin(42, input.size() - pos);
        while (end < input.size() && (input[end] & 0xc0) == 0x80)
            --end;
        if (end <= pos)
            return {};
        if (pos)
            result += "\r\n ";
        result += "=?UTF-8?B?" + input.mid(pos, end - pos).toBase64() + "?=";
        pos = end;
    }
    return result + "\r\n";
}
void payload(QByteArray &out, const QByteArray &data) {
    out += "Content-Transfer-Encoding: base64\r\n\r\n";
    auto encoded = data.toBase64();
    for (int pos = 0; pos < encoded.size(); pos += 76) {
        out.append(encoded.constData() + pos, qMin(76, encoded.size() - pos));
        out += "\r\n";
    }
    if (encoded.isEmpty())
        out += "\r\n";
}
QByteArray message(const QByteArray &title, const QByteArray &body) {
    if (title.size() > 4096 || title.contains('\r') || title.contains('\n') || title.contains('\0') ||
        body.size() > 10 * MiB - draft.size)
        return {};
    QByteArray out = subject(title);
    if (out.isEmpty())
        return {};
    out += "MIME-Version: 1.0\r\n";
    // Neither '-' nor '_' can occur in the base64 payloads.
    constexpr auto boundary = "--=_easy_draft_1";
    if (!draft.attachments.isEmpty()) {
        out += "Content-Type: multipart/mixed; boundary=\"=_easy_draft_1\"\r\n\r\n";
        out += boundary;
        out += "\r\n";
    }
    out += "Content-Type: text/plain; charset=UTF-8\r\n";
    payload(out, body);
    for (const auto &part : std::as_const(draft.attachments)) {
        out += boundary;
        out += "\r\nContent-Type: application/octet-stream\r\n";
        out += "Content-Disposition: attachment;\r\n filename*=UTF-8''" +
               QUrl::toPercentEncoding(part.name) + "\r\n";
        payload(out, part.contents);
    }
    if (!draft.attachments.isEmpty()) {
        out += boundary;
        out += "--\r\n";
    }
    return out;
}
} // namespace

extern "C" {
i32 e_draft_file(Object *name) {
    if (bytes(name).contains('\0'))
        return 0;
    auto path = playback::localPath(str(name).replace('\\', '/'));
    if (path.isEmpty())
        return 0;
    QFileInfo info(path);
    if (!info.isFile() || info.size() > draft.remaining())
        return 0;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return 0;
    auto contents = file.read(draft.remaining() + 1);
    return file.error() == QFileDevice::NoError && file.atEnd() &&
           draft.append(info.fileName(), std::move(contents));
}
i32 e_draft_append(Object *data, Object *name) {
    return !bytes(name).contains('\0') && draft.append(str(name), bytes(data));
}
void e_draft_clear() {
    draft = {};
}
Object *e_draft_message(Object *title, Object *body) {
    return new Text(message(bytes(title), bytes(body)));
}
Object *e_http_read(Object *address) {
    Response result;
    auto data =
        readHttp(bytes(address).contains('\0') ? QUrl{} : QUrl(str(address), QUrl::StrictMode), result);
    last = std::move(result);
    return new Text(std::move(data));
}
i32 e_http_status() {
    return last.status;
}
Object *e_http_error() {
    return text(last.error);
}
i32 e_http_online() {
#ifndef QT_NO_BEARERMANAGEMENT
    QT_WARNING_PUSH
    QT_WARNING_DISABLE_DEPRECATED
    return QNetworkConfigurationManager().isOnline();
    QT_WARNING_POP
#else
    error("当前 Qt 未启用网络在线状态支持");
#endif
}
}
} // namespace e::rt::internet
