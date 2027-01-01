#include "../rt_array.hpp"
#include <QtEndian>

using namespace e::rt;
namespace {
// The Windows profile functions preserve section order, comments, and the
// distinction between an empty value and deleting a key. QSettings would
// escape non-ASCII names and change those conventions.
class Profile {
    enum Encoding { Ansi, Utf8, Wide, Utf8Plain } encoding = Ansi;
    QString path;
    QStringList lines;
    QString newline = "\r\n";
    bool readable = false;
    static bool eq(const QString &a, const QString &b) { return a.compare(b, Qt::CaseInsensitive) == 0; }
    QString section(int i) const {
        auto line = lines.at(i).trimmed();
        if (!line.startsWith('['))
            return {};
        auto end = line.indexOf(']');
        return end < 2 ? QString{} : line.mid(1, end - 1).trimmed();
    }
    QByteArray encode(const QString &value) const {
        if (encoding == Wide) {
            QByteArray buf("\xff\xfe", 2);
            for (auto unit : value) {
                char data[2];
                qToLittleEndian<quint16>(unit.unicode(), data);
                buf.append(data, 2);
            }
            return buf;
        }
        if (encoding == Ansi)
            return ansi(value);
        return (encoding == Utf8 ? QByteArray("\xef\xbb\xbf", 3) : QByteArray{}) + value.toUtf8();
    }
    struct Match {
        int begin = -1, end = -1, item = -1;
    };
    Match find(const QString &group, const QString &key) const {
        Match m;
        for (int i = 0; i < lines.size(); ++i) {
            auto heading = section(i);
            if (!heading.isEmpty()) {
                if (m.begin >= 0) {
                    m.end = i;
                    return m;
                }
                if (eq(heading, group))
                    m.begin = i;
            } else if (m.begin >= 0 && m.item < 0) {
                auto line = lines.at(i).trimmed();
                int equals = line.indexOf('=');
                if (!line.startsWith(';') && equals > 0 && eq(line.left(equals).trimmed(), key))
                    m.item = i;
            }
        }
        m.end = lines.size();
        return m;
    }

public:
    explicit Profile(Object *name) : path(str(name).replace('\\', '/')) {
        if (path.isEmpty())
            return;
        QFile f(path);
        if (!f.exists()) {
            readable = true;
            return;
        }
        if (!f.open(QIODevice::ReadOnly) || f.size() > 64 * 1024 * 1024)
            return;
        auto data = f.readAll();
        if (f.error() != QFileDevice::NoError)
            return;
        QString body;
        if (data.startsWith("\xff\xfe")) {
            if (data.size() % 2)
                return;
            encoding = Wide;
            for (int i = 2; i < data.size(); i += 2)
                body += QChar(qFromLittleEndian<quint16>(data.constData() + i));
        } else if (data.startsWith("\xef\xbb\xbf")) {
            encoding = Utf8;
            body = QString::fromUtf8(data.mid(3));
        } else {
            body = QString::fromUtf8(data);
            if (body.toUtf8() != data)
                body = decode(data);
            else if (body.toLatin1() != data)
                encoding = Utf8Plain;
        }
        if (body.contains(QChar::Null))
            return;
        if (body.contains('\n') && !body.contains("\r\n"))
            newline = "\n";
        if (!body.isEmpty()) {
            lines = body.replace("\r\n", "\n").split('\n');
            if (lines.last().isEmpty())
                lines.removeLast();
        }
        readable = true;
    }
    QString read(const QString &group, const QString &key, const QString &fallback) const {
        auto m = find(group, key);
        if (m.item < 0)
            return fallback;
        auto value = lines.at(m.item).section('=', 1).trimmed();
        if (value.size() >= 2 && (value.startsWith('"') || value.startsWith('\'')) &&
            value.front() == value.back())
            value = value.mid(1, value.size() - 2);
        return value;
    }
    bool put(const QString &group, const QString &key, const QString &value, bool hasKey, bool hasValue) {
        if (!readable || group.isEmpty() || group.contains(']') ||
            (hasKey && (key.isEmpty() || key.contains('='))))
            return false;
        for (auto &part : {group, key, value})
            if (part.contains('\n') || part.contains('\r') || part.contains(QChar::Null))
                return false;
        auto m = find(group, key);
        if (!hasKey) {
            if (m.begin < 0)
                return true;
            lines.erase(lines.begin() + m.begin, lines.begin() + m.end);
        } else if (!hasValue) {
            if (m.item < 0)
                return true;
            lines.removeAt(m.item);
        } else if (m.item >= 0)
            lines[m.item] = lines.at(m.item).section('=', 0, 0) + "=" + value;
        else {
            if (m.begin < 0) {
                lines << "[" + group + "]";
                m.end = lines.size();
            }
            lines.insert(m.end, key + "=" + value);
        }
        auto data = encode(lines.isEmpty() ? QString{} : lines.join(newline) + newline);
        QSaveFile f(path);
        return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
    }
    Object *names() const {
        auto result = new Array(true);
        for (int i = 0; i < lines.size(); ++i) {
            auto title = section(i);
            if (title.isEmpty())
                continue;
            result->data.emplace_back();
            result->data.back().object = text(title);
        }
        result->dims.push_back(i32(result->data.size()));
        return result;
    }
};
} // namespace
extern "C" {
Object *e_ini_read(Object *path, Object *group, Object *key, Object *fallback) {
    return text(Profile(path).read(str(group), str(key), str(fallback)));
}
i32 e_ini_write(Object *path, Object *group, Object *key, Object *value, i32 hasKey, i32 hasValue) {
    return Profile(path).put(str(group), str(key), str(value), hasKey, hasValue);
}
Object *e_ini_names(Object *path) {
    return Profile(path).names();
}
}
