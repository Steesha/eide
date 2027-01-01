#include "storage.hpp"
#include <QElapsedTimer>
#include <QSaveFile>
#include <QThread>

namespace e {
BuildDirectory::~BuildDirectory() {
#ifdef Q_OS_WIN
    // Windows on ARM can keep the image mapped for over a second after
    // process exit. Retry promptly on release, even during parallel builds.
    if (isValid() && autoRemove()) {
        QElapsedTimer timer;
        timer.start();
        for (int delay = 10; timer.elapsed() < 3000; delay = qMin(160, delay * 2)) {
            if (QDir(path()).removeRecursively()) {
                setAutoRemove(false);
                return;
            }
            QThread::msleep(delay);
        }
    }
#endif
}
Str memberPath(const Str &root, const Str &file) {
    require(!file.isEmpty() && !QDir::isAbsolutePath(file) && !file.contains('\\') && !file.contains(':') &&
                !file.contains(QChar::Null) && QDir::cleanPath(file) == file && !file.startsWith("../") &&
                file != ".." && file != ".",
            "工程路径无效 " + file);
    Str name = root;
    for (auto &part : file.split('/')) {
        name += "/" + part;
        require(!QFileInfo(name).isSymLink(), "工程路径包含符号链接 " + file);
    }
    return name;
}
Bytes readFile(const Str &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        fail("无法读取 " + path + " " + f.errorString());
    require(f.size() <= maxProjectBytes, "文件过大 " + path);
    auto data = f.readAll();
    require(f.error() == QFileDevice::NoError, "读取失败 " + path);
    return data;
}
void saveFile(const Str &path, const Bytes &bytes) {
#ifdef Q_OS_WIN
    unsigned delay = 10;
#endif
    for (;;) {
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            fail("写入失败 " + path + " 无法创建临时文件 " + f.errorString());
        if (f.write(bytes) != bytes.size())
            fail("写入失败 " + path + " " + f.errorString());
        if (f.commit())
            return;
#ifdef Q_OS_WIN
        // A background module scan can briefly hold the old file without
        // delete sharing. Keep the atomic replacement even on retries.
        if (f.error() == QFileDevice::RenameError && delay <= 160) {
            QThread::msleep(delay);
            delay *= 2;
            continue;
        }
#endif
        fail("写入失败 " + path + " 无法提交文件 " + f.errorString());
    }
}
Str utf8(const Bytes &bytes) {
    auto b = bytes.startsWith("\xef\xbb\xbf") ? bytes.mid(3) : bytes;
    Str s = Str::fromUtf8(b);
    require(!s.contains(QChar::Null) && s.toUtf8() == b, "需要有效的 UTF-8 文本");
    return s;
}
Json json(const Bytes &bytes) {
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(utf8(bytes).toUtf8(), &error);
    require(doc.isObject(), Str("JSON 解析失败，位置 %1  %2").arg(error.offset).arg(error.errorString()));
    return doc.object();
}
Bytes dump(const Json &j) {
    return QJsonDocument(j).toJson(QJsonDocument::Indented);
}
} // namespace e
