#include "../rt.hpp"
#include "http.hpp"
#include "playback.hpp"
#include <QNetworkProxy>
#include <limits>
#include <memory>

namespace e::rt::download {
namespace {
constexpr int maxChunk = 1024 * 1024;
constexpr qint64 maxBytes = std::numeric_limits<i32>::max();
struct Defaults {
    int chunk = 20480, delay = 0, retries = 0;
};
struct Settings {
    QString source, path;
    bool rename;
    int rate, chunk, connectTimeout, readTimeout;
};
struct Source {
    QString local, target;
    QUrl url;
    bool operator==(const Source &other) const {
        return local == other.local && url == other.url && target == other.target;
    }
};
struct Snapshot {
    int total, done;
};
enum State { Failed = -1, Idle, Running, Paused, Complete };
int nextNumber() {
    static std::atomic<quint32> next{0};
    quint32 n;
    do
        n = ++next & 0x7fffffffu;
    while (!n);
    return int(n);
}
bool safeLeaf(const QString &leaf) {
    if (leaf.isEmpty() || leaf == "." || leaf == ".." || leaf.size() > 255)
        return false;
    for (auto ch : leaf)
        if (ch.unicode() < 32 || ch == '/' || ch == '\\' || ch == ':')
            return false;
#ifdef Q_OS_WIN
    auto stem = leaf.section('.', 0, 0).trimmed().toUpper();
    if (leaf.endsWith('.') || leaf.endsWith(' ') || stem == "CON" || stem == "NUL" || stem == "AUX" ||
        stem == "PRN" || stem == "CONIN$" || stem == "CONOUT$")
        return false;
    if (stem.size() == 4 && (stem.startsWith("COM") || stem.startsWith("LPT")) && stem.at(3).isNumber())
        return false;
#endif
    return true;
}
bool occupied(const QString &name) {
    QFileInfo info(name);
    return info.exists() || info.isSymLink();
}
QString available(const QString &name, bool rename) {
    if (!occupied(name))
        return name;
    if (!rename)
        return {};
    QFileInfo file(name);
    auto extension = file.suffix();
    auto root = extension.isEmpty() ? file.fileName() : file.completeBaseName();
    if (!extension.isEmpty())
        extension.prepend('.');
    for (int i = 1; i <= 256; ++i) {
        auto candidate = file.dir().absoluteFilePath(root + " (" + QString::number(i) + ")" + extension);
        if (!occupied(candidate))
            return candidate;
    }
    return {};
}
QString resolve(const Settings &s, Source &out) {
    if (s.source.isEmpty() || s.path.isEmpty() || s.source.contains(QChar::Null) ||
        s.path.contains(QChar::Null) || s.source.size() > 16384 || s.path.size() > 16384)
        return "请指定有效的文件地址和本地保存路径";
    auto input = s.source;
    QUrl url(input, QUrl::StrictMode);
    QString name;
    if (url.isLocalFile()) {
        if (!url.isValid() || !url.host().isEmpty() || url.hasQuery() || url.hasFragment())
            return "本地来源必须是普通文件";
        input = url.toLocalFile();
    }
    if (http::allowed(url)) {
        out.url = url.adjusted(QUrl::RemoveFragment);
        name = url.fileName(QUrl::FullyDecoded);
    } else {
#ifdef Q_OS_WIN
        bool drive = input.size() >= 3 && input.at(0).isLetter() && input.at(1) == ':' &&
                     (input.at(2) == '\\' || input.at(2) == '/');
#else
        bool drive = false;
#endif
        if ((!url.scheme().isEmpty() && !url.isLocalFile() && !drive) || input.contains("://"))
            return "仅支持无身份验证的 HTTP(S) 地址或本地文件";
        input.replace('\\', '/');
        if (!safeLeaf(input.section('/', -1)))
            return "本地来源必须是普通文件";
        auto path = playback::localPath(input);
        QFileInfo file(path);
        if (path.isEmpty() || !file.isFile() || file.size() > maxBytes)
            return "本地来源无效或超过整数型文件长度上限";
        out.local = file.canonicalFilePath();
        if (out.local.isEmpty() || out.local.startsWith("//"))
            return "本地来源路径无效";
        name = file.fileName();
    }
    auto target = QString(s.path).replace('\\', '/');
    if (target.endsWith('/')) {
        if (!safeLeaf(name))
            return "无法根据来源确定文件名，请指定完整保存路径";
        target += name;
    }
    if (!safeLeaf(target.section('/', -1)))
        return "目标文件名无效";
    auto path = playback::localPath(target);
    if (path.isEmpty())
        return "目标必须是普通本地文件路径";
    QFileInfo dest(path);
    auto parent = dest.dir().canonicalPath();
    if (parent.isEmpty() || parent.startsWith("//"))
        return "目标目录不存在或不在本机";
    out.target = QDir(parent).absoluteFilePath(dest.fileName());
    return {};
}

// All file, timer and network objects have one thread affinity, including
// when the caller is a console program without a running GUI event loop.
struct Dispatcher {
    QThread thread;
    QObject *root = new QObject;
    Defaults defaults;
    qint64 delta = 0;
    int active = 0;
    Dispatcher() {
        root->moveToThread(&thread);
        QObject::connect(&thread, &QThread::finished, root, &QObject::deleteLater);
        thread.start();
    }
    ~Dispatcher() {
        thread.quit();
        thread.wait();
    }
    template <class F> void run(F callback) {
        if (QThread::currentThread() == &thread)
            callback();
        else
            QMetaObject::invokeMethod(root, callback, Qt::BlockingQueuedConnection);
    }
};
std::shared_ptr<Dispatcher> dispatcher() {
    static auto instance = std::make_shared<Dispatcher>();
    return instance;
}
struct Transfer {
    Dispatcher &io;
    const int id;
    int stream = 0;
    Defaults options;
    Settings settings{};
    Source source;
    QString path, problem;
    int state = Idle, retryCount = 0;
    qint64 cursor = 0, done = 0, total = -1, sampled = 0, credit = 0;
    QElapsedTimer rateClock, activity;
    QTimer timer;
    QFile input;
    QDateTime modified;
    std::unique_ptr<QTemporaryFile> staging;
    std::unique_ptr<QNetworkAccessManager> network;
    QNetworkReply *reply = nullptr;
    QUrl resolvedUrl;
    QByteArray validator;
    qint64 requested = 0;
    bool haveHeaders = false;
    // Checkpoints are process-local opaque IDs. No caller-supplied bytes
    // are interpreted as a path, position to write, or authority to append.
    QMap<QByteArray, Snapshot> checkpoints;
    QQueue<QByteArray> order;
    Transfer(Dispatcher &dispatcher, int number) : io(dispatcher), id(number) {
        timer.setSingleShot(true);
        timer.setTimerType(Qt::PreciseTimer);
        QObject::connect(&timer, &QTimer::timeout, &timer, [this] { pump(); });
    }
    ~Transfer() { stopIo(); }
    void closeReply() {
        if (!reply)
            return;
        if (reply->isRunning())
            reply->abort();
        reply->deleteLater();
        reply = nullptr;
    }
    void stopIo() {
        timer.stop();
        closeReply();
        if (input.isOpen())
            input.close();
        if (state == Running)
            --io.active;
    }
    bool reject(const QString &failure) {
        problem = failure;
        if (state == Idle)
            state = Failed;
        return false;
    }
    bool fail(const QString &failure) {
        stopIo();
        state = Failed;
        problem = failure;
        return false;
    }
    void retry(const QString &reason) {
        closeReply();
        if (retryCount >= options.retries) {
            fail(reason);
            return;
        }
        ++retryCount;
        timer.start(qMax(1, options.delay));
    }
    bool begin(const Settings &config, bool resume, const QByteArray &checkpoint) {
        if (state == Running)
            return reject("当前对象已有活动下载");
        if (io.active >= 32)
            return reject("同时下载的文件过多");
        if (config.chunk < 0 || config.chunk > io.defaults.chunk || config.rate < 0 ||
            config.connectTimeout < 0 || config.readTimeout < 0)
            return reject("下载参数或接收块大小无效");
        Source wanted;
        auto issue = resolve(config, wanted);
        if (!issue.isEmpty())
            return reject(issue);
        if (resume) {
            if ((state != Paused && state != Failed) || !staging || !checkpoints.contains(checkpoint) ||
                !(wanted == source))
                return reject("断点不属于当前任务，或来源和目标路径已改变");
            if (occupied(path))
                return reject("目标文件已存在，不会覆盖");
            if (staging->size() != done)
                return reject("下载暂存长度已改变");
            if (!source.local.isEmpty()) {
                QFileInfo f(source.local);
                if (f.size() != total || f.lastModified() != modified)
                    return reject("来源文件已改变");
            }
        } else {
            auto destination = available(wanted.target, config.rename);
            if (destination.isEmpty())
                return reject("目标文件已存在，不会覆盖");
            auto temp = std::make_unique<QTemporaryFile>(
                QFileInfo(destination).dir().filePath(".ecc-download-XXXXXX"));
            if (!temp->open())
                return reject("无法在目标目录暂存下载");
            path = destination;
            source = wanted;
            staging = std::move(temp);
            done = sampled = 0;
            total = -1;
            retryCount = 0;
            resolvedUrl = QUrl{};
            validator.clear();
            checkpoints.clear();
            order.clear();
            network.reset();
        }
        settings = config;
        options = io.defaults;
        if (!settings.chunk)
            settings.chunk = options.chunk;
        if (!settings.connectTimeout)
            settings.connectTimeout = 20000;
        if (!settings.readTimeout)
            settings.readTimeout = 20000;
        cursor = credit = 0;
        stream = nextNumber();
        problem.clear();
        state = Running;
        ++io.active;
        rateClock.start();
        if (!source.local.isEmpty()) {
            input.setFileName(source.local);
            if (!input.open(QIODevice::ReadOnly) || input.isSequential() || input.size() > maxBytes)
                return fail("无法读取本地文件");
            if (!resume) {
                modified = input.fileTime(QFileDevice::FileModificationTime);
                total = input.size();
            }
            if (!staging->seek(0))
                return fail("读取暂存数据失败");
        } else if (!network) {
            network = std::make_unique<QNetworkAccessManager>();
            network->setProxy(QNetworkProxy::NoProxy);
        }
        timer.start(1);
        return true;
    }
    QByteArray snapshot(bool pause) {
        if ((pause && state != Running) || state == Idle || (state == Failed && !staging)) {
            reject("没有可用的下载任务");
            return {};
        }
        if (staging && !staging->flush()) {
            fail("写入暂存数据失败");
            return {};
        }
        if (pause) {
            stopIo();
            state = Paused;
        }
        if (!order.isEmpty()) {
            auto last = checkpoints.value(order.back());
            if (last.total == total && last.done == done)
                return order.back();
        }
        auto key = QUuid::createUuid().toRfc4122();
        if (order.size() >= 256)
            checkpoints.remove(order.dequeue());
        checkpoints.insert(key, {int(total), int(done)});
        order.enqueue(key);
        return key;
    }
    bool setRate(int rate) {
        if (rate < 0 || state != Running)
            return reject("请为活动任务指定非负限速");
        settings.rate = rate;
        credit = 0;
        rateClock.restart();
        if (timer.isActive() && (reply || input.isOpen()))
            timer.start(1);
        return true;
    }
    int number(int field) {
        switch (field) {
            case 0: {
                int bytes = int(done - sampled);
                sampled = done;
                return bytes;
            }
            case 1:
                return int(done);
            case 2:
                return retryCount;
            case 3:
                return id;
            case 4:
                return state == Running ? stream : 0;
            case 5:
                return state;
            default:
                return -1;
        }
    }
    void request() {
        requested = !validator.isEmpty() && done > 0 && (total < 0 || done < total) ? done : 0;
        reply = http::get(*network, source.url, requested);
        if (!reply) {
            fail("无效的 HTTP(S) 下载地址");
            return;
        }
        haveHeaders = false;
        activity.start();
        timer.start(5);
    }
    bool idle() {
        if (activity.elapsed() >= (haveHeaders ? settings.readTimeout : settings.connectTimeout)) {
            retry("HTTP 下载超时");
            return false;
        }
        timer.start(5);
        return false;
    }
    void networkError() {
        switch (reply->error()) {
            case QNetworkReply::ConnectionRefusedError:
            case QNetworkReply::RemoteHostClosedError:
            case QNetworkReply::TemporaryNetworkFailureError:
            case QNetworkReply::TimeoutError:
            case QNetworkReply::ServiceUnavailableError:
                retry("HTTP 传输中断");
                return;
            default:
                fail("HTTP 请求失败或传输未完成");
                return;
        }
    }
    bool headers() {
        int code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (!code || (code >= 300 && code < 400)) {
            if (!reply->isFinished())
                return idle();
            networkError();
            return false;
        }
        if (code == 408 || code == 429 || (code >= 500 && code < 600)) {
            retry("HTTP 状态码 " + QString::number(code));
            return false;
        }
        if (code != 200 && code != 206)
            return fail("HTTP 状态码 " + QString::number(code));
        auto coding = reply->rawHeader("Content-Encoding").trimmed().toLower();
        if (!coding.isEmpty() && coding != "identity")
            return fail("不能对已压缩的传输进行字节校验");
        auto url = reply->url().adjusted(QUrl::RemoveFragment);
        if (!http::allowed(url) || (done && url != resolvedUrl))
            return fail("下载最终地址改变");
        QByteArray tag = reply->rawHeader("ETag").trimmed();
        if (tag.size() < 2 || tag.size() > 1024 || !tag.startsWith('"') || !tag.endsWith('"'))
            tag.clear();
        if (done && !validator.isEmpty() && validator != tag)
            return fail("下载来源 ETag 改变，已停止续传");
        qint64 size = -1;
        if (reply->hasRawHeader("Content-Length")) {
            bool valid = false;
            size = reply->rawHeader("Content-Length").trimmed().toLongLong(&valid);
            if (!valid || size < 0 || size > maxBytes)
                return fail("文件长度超出整数型范围");
        }
        if (code == 206) {
            // Byte-range responses are acceptable only when explicitly
            // requested and bound to a matching strong entity tag.
            auto raw = reply->rawHeader("Content-Range").trimmed().toLower();
            if (!requested || tag.isEmpty() || raw.size() > 64 || !raw.startsWith("bytes "))
                return fail("未请求的分段响应");
            int dash = raw.indexOf('-', 6), slash = raw.indexOf('/', dash + 1);
            if (dash <= 6 || slash <= dash + 1)
                return fail("分段响应缺少字节范围");
            bool a, b, c;
            auto start = raw.mid(6, dash - 6).toLongLong(&a);
            auto last = raw.mid(dash + 1, slash - dash - 1).toLongLong(&b);
            auto full = raw.mid(slash + 1).toLongLong(&c);
            if (!a || !b || !c || start != requested || full <= start || full > maxBytes ||
                last != full - 1 || (size >= 0 && size != full - start))
                return fail("分段响应与断点不匹配");
            cursor = start;
            size = full;
        } else {
            if (reply->hasRawHeader("Content-Range"))
                return fail("完整响应不应包含分段范围");
            // Servers without validators (or which ignored Range) are
            // compared byte-for-byte against the retained prefix.
            cursor = 0;
        }
        if (done && size >= 0 && (size < done || (total >= 0 && total != size)))
            return fail("下载来源长度已改变");
        if (size >= 0 || !done)
            total = size;
        validator = tag;
        resolvedUrl = url;
        if (!staging->seek(cursor))
            return fail("无法读取暂存数据");
        haveHeaders = true;
        activity.restart();
        return true;
    }
    void complete() {
        if (cursor != done || (total >= 0 && done != total)) {
            fail("实际传输长度与预期不符");
            return;
        }
        if (input.isOpen() &&
            (input.size() != total || input.fileTime(QFileDevice::FileModificationTime) != modified)) {
            fail("本地来源在读取期间发生变化");
            return;
        }
        if (!staging->flush() || staging->size() != done) {
            fail("写入暂存文件失败");
            return;
        }
        // The temporary file is in the destination directory. QFile::rename
        // fails if a file appeared while the transfer was in flight.
        if (occupied(path) || !staging->rename(path)) {
            fail("目标文件已存在或无法提交，不会覆盖");
            return;
        }
        staging->setAutoRemove(false);
        staging.reset();
        total = done;
        stopIo();
        problem.clear();
        state = Complete;
    }
    bool consume(const QByteArray &data) {
        if (cursor + data.size() > maxBytes || (total >= 0 && cursor + data.size() > total))
            return fail("传输长度超过文件上限");
        int checked = int(qMin<qint64>(done - cursor, data.size()));
        if (checked) {
            if (staging->read(checked) != data.left(checked))
                return fail("来源与已下载数据不一致，已停止续传");
            cursor += checked;
            if (cursor == done && !staging->seek(done))
                return fail("无法定位断点");
        }
        int n = data.size() - checked;
        if (n && staging->write(data.constData() + checked, n) != n)
            return fail("写入暂存文件失败");
        cursor += n;
        done += n;
        io.delta = qMin(maxBytes, io.delta + n);
        return true;
    }
    void pump() {
        if (state != Running)
            return;
        bool local = !source.local.isEmpty();
        if (!local) {
            if (!reply) {
                request();
                return;
            }
            if (!haveHeaders && !headers())
                return;
        }
        if (settings.rate) {
            credit = qMin<qint64>(qint64(settings.rate) * 1000,
                                  credit + qMin<qint64>(1000, rateClock.restart()) * settings.rate);
        }
        // Limit per-tick work, even for one-byte block sizes. Control calls
        // and other objects on this dispatcher must remain responsive.
        int budget = maxChunk;
        for (int block = 0; block < 64 && budget > 0; ++block) {
            qint64 ready = local ? total - cursor : reply->bytesAvailable();
            if (ready <= 0) {
                if (local)
                    complete();
                else if (!reply->isFinished())
                    idle();
                else if (reply->error() != QNetworkReply::NoError)
                    networkError();
                else if (total >= 0 && cursor < total)
                    retry("HTTP 响应不完整");
                else
                    complete();
                return;
            }
            int n = int(qMin<qint64>(qMin(settings.chunk, budget), ready));
            if (cursor < done)
                n = int(qMin<qint64>(n, done - cursor));
            else if (settings.rate) {
                n = int(qMin<qint64>(n, credit / 1000));
                if (!n) {
                    if (!local)
                        activity.restart();
                    timer.start(int(qBound<qint64>(1, (1999 - credit) / settings.rate, 50)));
                    return;
                }
            }
            auto data = local ? input.read(n) : reply->read(n);
            if (data.isEmpty()) {
                fail("下载源在到达预期长度前结束");
                return;
            }
            if (settings.rate && cursor == done)
                credit -= data.size() * 1000LL;
            budget -= data.size();
            if (!consume(data))
                return;
            if (!local)
                activity.restart();
        }
        timer.start(1);
    }
};
struct Owner {
    const int id = nextNumber();
    std::shared_ptr<Dispatcher> io = dispatcher();
    Transfer *task = nullptr;
    ~Owner() {
        if (task)
            io->run([&] { delete task; });
    }
    template <class F> auto invoke(F action) {
        decltype(action(*task)) result{};
        io->run([&] {
            if (!task)
                task = new Transfer(*io, id);
            result = action(*task);
        });
        return result;
    }
};
struct Handle final : NativeObject {
    std::shared_ptr<Owner> owner = std::make_shared<Owner>();
    Handle *clone() const override { return new Handle(*this); }
};
struct Reserved final : NativeObject {
    Reserved *clone() const override { return new Reserved; }
};
} // namespace

extern "C" {
Object *e_download_new() {
    return new Handle;
}
Object *e_download_reserved() {
    return new Reserved;
}
i32 e_download_options(i32 chunk, i32 delay, i32 retries) {
    if (chunk < 0 || chunk > maxChunk || delay < 0 || delay > 600000 || retries < 0 || retries > 8)
        return 0;
    auto io = dispatcher();
    io->run([&] {
        if (chunk)
            io->defaults = {chunk, delay, retries};
        else
            io->defaults.delay = delay;
    });
    return 1;
}
i32 e_download_delta() {
    auto io = dispatcher();
    i32 value = 0;
    io->run([&] {
        value = i32(io->delta);
        io->delta = 0;
    });
    return value;
}
i32 e_download_begin(Handle *obj, Object *source, Object *path, i32 rename, i32 rate, i32 chunk,
                     i32 connectTimeout, i32 readTimeout, i32 resume, Object *data) {
    if (bytes(source).contains('\0') || bytes(path).contains('\0'))
        return obj->owner->invoke([](Transfer &t) { return t.reject("来源和目标路径不能包含空字符"); });
    Settings config{str(source), str(path), bool(rename), rate, chunk, connectTimeout, readTimeout};
    return obj->owner->invoke([&](Transfer &t) { return t.begin(config, resume, bytes(data)); });
}
i32 e_download_save(Handle *obj, i32 pause, Object **output) {
    if (!output)
        return 0;
    auto token = obj->owner->invoke([&](Transfer &t) { return t.snapshot(pause); });
    if (token.isEmpty())
        return 0;
    release(*output);
    *output = new Text(token);
    return 1;
}
i32 e_download_read(Handle *obj, Object *data, i32 *total, i32 *done) {
    auto token = bytes(data);
    if (token.size() != 16 || !total || !done)
        return 0;
    return obj->owner->invoke([&](Transfer &t) {
        auto it = t.checkpoints.constFind(token);
        if (it == t.checkpoints.cend())
            return false;
        *total = it->total;
        *done = it->done;
        return true;
    });
}
i32 e_download_limit(Handle *obj, i32 rate) {
    return obj->owner->invoke([&](Transfer &t) { return t.setRate(rate); });
}
i32 e_download_number(Handle *obj, i32 field) {
    if (field == 3)
        return obj->owner->id;
    return obj->owner->invoke([&](Transfer &t) { return t.number(field); });
}
Object *e_download_text(Handle *obj, i32 field) {
    return text(obj->owner->invoke([&](Transfer &t) { return field ? t.problem : t.path; }));
}
i32 e_download_wait(Handle *obj, i32 timeout) {
    QElapsedTimer time;
    time.start();
    for (;;) {
        auto state = e_download_number(obj, 5);
        if (state != Running)
            return state == Complete;
        if (timeout >= 0 && time.elapsed() >= timeout)
            return 0;
        QThread::msleep(5);
    }
}
i32 e_download_reject(Handle *obj, Object *message) {
    auto reason = str(message);
    return obj->owner->invoke([&](Transfer &t) { return t.reject(reason); });
}
}
} // namespace e::rt::download
