#pragma once
#include "../libs/dates.hpp"
#include <cstring>
#include <memory>

namespace e::rt::mail {
constexpr int maxBytes = 16 * 1024 * 1024, maxParts = 512, maxDepth = 16, maxHeader = 256 * 1024;
struct Failure {
    QString message;
};
[[noreturn]] inline void fail(const QString &why) {
    throw Failure{why};
}
struct Attachment {
    QString type, filename, encoding, name;
    QByteArray data;
    bool embedded = false;
};
struct Message {
    QByteArray raw;
    int bodyStart = 0;
    QString address, sender, subject, reply, uid, plain, html;
    double date = 0;
    QVector<Attachment> parts;
};
using Mail = std::shared_ptr<const Message>;
using Fields = QMap<QByteArray, QByteArray>;

inline QString decoded(const QByteArray &data, QByteArray charset = {}) {
    charset = charset.trimmed().toLower();
    if (charset == "gb2312" || charset == "gbk" || charset == "cp936")
        charset = "gb18030";
    auto codec = charset.isEmpty() || charset.size() > 80 ? nullptr : QTextCodec::codecForName(charset);
    if (!codec)
        codec = QTextCodec::codecForUtfText(data, nullptr);
    if (codec)
        return codec->toUnicode(data);
    QTextCodec::ConverterState status;
    auto s = QTextCodec::codecForName("UTF-8")->toUnicode(data.constData(), data.size(), &status);
    if (!status.invalidChars && !status.remainingChars)
        return s;
    auto gb = QTextCodec::codecForName("GB18030");
    return gb ? gb->toUnicode(data) : QString::fromLatin1(data);
}
inline int hex(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    return -1;
}
inline bool quotedPrintable(const QByteArray &input, QByteArray &out, bool word, bool partial = false) {
    out.clear();
    out.reserve(input.size());
    for (int i = 0; i < input.size(); ++i) {
        auto c = input[i];
        if (c != '=') {
            out.append(word && c == '_' ? ' ' : c);
            continue;
        }
        if (!word && i + 1 < input.size() && input[i + 1] == '\n') {
            ++i;
            continue;
        }
        if (i + 2 >= input.size())
            return partial;
        if (!word && input[i + 1] == '\r' && input[i + 2] == '\n') {
            i += 2;
            continue;
        }
        int hi = hex(input[i + 1]), lo = hex(input[i + 2]);
        if (hi < 0 || lo < 0)
            return false;
        out.append(char(hi * 16 + lo));
        i += 2;
    }
    return true;
}
inline bool base64(const QByteArray &input, QByteArray &out, bool partial = false) {
    QByteArray data;
    data.reserve(input.size());
    for (auto c : input)
        if (c != '\r' && c != '\n' && c != ' ' && c != '\t')
            data.append(c);
    if (partial)
        data.chop(data.size() % 4);
    auto value = QByteArray::fromBase64Encoding(data, QByteArray::AbortOnBase64DecodingErrors);
    if (!value)
        return false;
    out = std::move(value.decoded);
    return true;
}
// RFC 2047 encoded words. Adjacent encoded words can use different
// character sets. Only their separating whitespace is discarded.
inline QString words(const QByteArray &raw) {
    int previous = 0, p = 0;
    QString result;
    while ((p = raw.indexOf("=?", p)) >= 0) {
        int start = p;
        p += 2;
        int end = qMin(raw.size(), start + 1024);
        int q = p;
        while (q < end && raw[q] != '?' && q - p <= 80)
            ++q;
        if (q == p || q + 3 >= end || raw[q + 2] != '?')
            continue;
        int tail = q + 3;
        while (tail + 1 < end && !(raw[tail] == '?' && raw[tail + 1] == '='))
            ++tail;
        if (tail + 1 >= end)
            continue;
        QByteArray data;
        auto payload = raw.mid(q + 3, tail - q - 3);
        char kind = raw[q + 1];
        if (kind == 'q' || kind == 'Q') {
            if (!quotedPrintable(payload, data, true))
                continue;
        } else if (kind == 'b' || kind == 'B') {
            if (!base64(payload, data))
                continue;
        } else
            continue;
        auto literal = raw.mid(previous, start - previous);
        if (!previous || !literal.trimmed().isEmpty())
            result += decoded(literal);
        auto charset = raw.mid(p, q - p);
        int lang = charset.indexOf('*');
        if (lang >= 0)
            charset.truncate(lang);
        result += decoded(data, charset);
        p = previous = tail + 2;
    }
    return result + decoded(raw.mid(previous));
}
struct MediaType {
    QByteArray name;
    Fields params;
    explicit MediaType(const QByteArray &raw) {
        auto sep = raw.indexOf(';');
        name = (sep < 0 ? raw : raw.left(sep)).trimmed().toLower();
        int p = sep < 0 ? raw.size() : sep + 1;
        while (p < raw.size()) {
            int key = p;
            while (p < raw.size() && raw[p] != '=' && raw[p] != ';')
                ++p;
            if (p == raw.size())
                break;
            if (raw[p] == ';') {
                ++p;
                continue;
            }
            auto label = raw.mid(key, p - key).trimmed().toLower();
            ++p;
            while (p < raw.size() && (raw[p] == ' ' || raw[p] == '\t'))
                ++p;
            QByteArray value;
            if (p < raw.size() && raw[p] == '"') {
                ++p;
                while (p < raw.size()) {
                    char c = raw[p++];
                    if (c == '"')
                        break;
                    if (c == '\\' && p < raw.size() && (raw[p] == '"' || raw[p] == '\\'))
                        c = raw[p++];
                    value += c;
                }
                while (p < raw.size() && raw[p] != ';')
                    ++p;
            } else {
                int start = p;
                while (p < raw.size() && raw[p] != ';')
                    ++p;
                value = raw.mid(start, p - start).trimmed();
            }
            ++p;
            if (params.size() >= 256)
                fail("邮件类型参数过多");
            if (!label.isEmpty())
                params.insert(label, value);
        }
    }
    QString parameter(const QByteArray &key) const {
        QByteArray data, charset;
        // RFC 2231 allows the encoded bytes of a single multibyte character
        // to span several numbered parameters. Decode only after joining.
        auto get = [&](const QByteArray &tag, bool first) {
            auto it = params.constFind(tag + '*');
            if (it == params.cend()) {
                if (!params.contains(tag))
                    return false;
                data += params.value(tag);
                return true;
            }
            auto s = it.value();
            if (first) {
                int a = s.indexOf('\''), b = a >= 0 ? s.indexOf('\'', a + 1) : -1;
                if (b >= 0) {
                    charset = s.left(a);
                    s.remove(0, b + 1);
                }
            }
            data += QByteArray::fromPercentEncoding(s);
            return true;
        };
        if (params.contains(key + '*'))
            get(key, true);
        else if (get(key + "*0", true)) {
            for (int i = 1; i < 256 && get(key + '*' + QByteArray::number(i), false); ++i) {
            }
        } else
            data = params.value(key);
        return charset.isEmpty() ? words(data) : decoded(data, charset);
    }
};
inline QByteArray unquote(QByteArray value) {
    value = value.trimmed();
    if (value.size() >= 2 && value.startsWith('"') && value.endsWith('"')) {
        value = value.mid(1, value.size() - 2);
        value.replace("\\\"", "\"");
        value.replace("\\\\", "\\");
    }
    return value;
}
inline QString idText(QByteArray value) {
    value = value.trimmed();
    if (value.startsWith('<') && value.endsWith('>'))
        value = value.mid(1, value.size() - 2);
    return decoded(value.trimmed());
}
struct Address {
    QString name, email;
};
inline Address address(const QByteArray &value) {
    int left = -1, right = -1, end = value.size();
    bool quote = false;
    for (int p = 0; p < value.size(); ++p) {
        char c = value[p];
        if (c == '\\' && quote) {
            ++p;
            continue;
        }
        if (c == '"')
            quote = !quote;
        if (quote)
            continue;
        if (c == '<')
            left = p;
        if (c == '>' && left >= 0) {
            right = p;
            break;
        }
        if (c == ',' || c == ';') {
            end = p;
            break;
        }
    }
    if (right >= 0)
        return {words(unquote(value.left(left))), decoded(value.mid(left + 1, right - left - 1).trimmed())};
    auto first = value.left(end).trimmed();
    int at = first.lastIndexOf('(');
    if (at >= 0 && first.endsWith(')'))
        return {words(first.mid(at + 1, first.size() - at - 2).trimmed()),
                decoded(first.left(at).trimmed())};
    return {{}, decoded(unquote(first))};
}
inline QString leaf(QString name) {
    name.replace('\\', '/');
    name = name.section('/', -1).trimmed();
    for (int i = 0; i < name.size(); ++i)
        if (name.at(i).unicode() < 32 || name.at(i) == ':' || name.at(i).unicode() == 127)
            name[i] = '_';
    if (name == "." || name == "..")
        return {};
    return name;
}
inline double messageDate(const QByteArray &raw) {
    if (raw.isEmpty() || raw.size() > 256)
        return 0;
    auto value = QString::fromLatin1(raw).section('(', 0, 0).simplified();
    auto d = QDateTime::fromString(value, Qt::RFC2822Date);
    if (!d.isValid()) {
        if (value.contains(','))
            value = value.section(',', 1).trimmed();
        value = value.section(' ', 0, 3);
        for (const auto format : {"d MMM yyyy HH:mm:ss", "d MMM yyyy HH:mm"}) {
            d = QLocale::c().toDateTime(value, format);
            if (d.isValid())
                break;
        }
    }
    // Easy Language dates contain civil time, without a UTC offset.
    return d.isValid() ? serial(d.date(), d.time()) : 0;
}
inline int nextLine(const QByteArray &raw, int start, int end) {
    auto first = raw.constData();
    auto p = static_cast<const char *>(std::memchr(first + start, '\n', size_t(end - start)));
    return p ? int(p - first) + 1 : end;
}
class Reader {
    std::shared_ptr<Message> message = std::make_shared<Message>();
    const QByteArray raw;
    int nodes = 0, headerBytes = 0;
    int withoutBreak(int start, int end) const {
        if (end > start && raw[end - 1] == '\n') {
            --end;
            if (end > start && raw[end - 1] == '\r')
                --end;
        }
        return end;
    }
    Fields headers(int &pos, int end, bool root, bool partial) {
        Fields fields;
        QByteArray last;
        int start = pos, lines = 0;
        while (pos < end) {
            int first = pos;
            pos = nextLine(raw, pos, end);
            headerBytes += pos - first;
            if (++lines > 2048 || pos - start > maxHeader || headerBytes > 4 * maxHeader)
                fail("邮件头超出限制");
            int finish = withoutBreak(first, pos);
            if (first == finish)
                break;
            auto line = raw.mid(first, finish - first);
            if (line.contains('\0') || line.contains('\r'))
                fail("邮件头包含无效字符");
            if (line[0] == ' ' || line[0] == '\t') {
                if (last.isEmpty())
                    fail("邮件头续行无对应字段");
                fields[last] += ' ';
                fields[last] += line.trimmed();
                continue;
            }
            auto colon = line.indexOf(':');
            if (colon <= 0 || colon > 127)
                fail("邮件头字段格式无效");
            last = line.left(colon).toLower();
            for (auto c : last)
                if (c < '!' || c > '~')
                    fail("邮件头字段名无效");
            fields.insert(last, line.mid(colon + 1).trimmed());
        }
        if (root && fields.isEmpty() && !partial)
            fail("没有可读取的邮件头");
        return fields;
    }
    void metadata(const Fields &fields, int pos) {
        message->bodyStart = pos;
        auto sender = address(fields.value("from", fields.value("sender")));
        message->sender = sender.name;
        message->address = sender.email;
        message->reply = address(fields.value("reply-to")).email;
        message->subject = words(fields.value("subject"));
        message->date = messageDate(fields.value("date"));
        message->uid = decoded(fields.value("x-uidl").trimmed());
        if (message->uid.isEmpty())
            message->uid = idText(fields.value("message-id"));
    }
    // A boundary must occupy an entire line. Prefixes inside a binary part,
    // the preamble and the epilogue never become attachment payload.
    void multipart(int start, int end, int depth, bool partial, const MediaType &type, bool related) {
        auto delimiter = type.params.value("boundary");
        if (delimiter.isEmpty() || delimiter.size() > 200 || delimiter.contains('\r') ||
            delimiter.contains('\n'))
            fail("缺少有效的 MIME 分隔符");
        delimiter.prepend("--");
        int previous = -1;
        for (int pos = start; pos < end;) {
            int first = pos;
            pos = nextLine(raw, pos, end);
            if (pos - first < delimiter.size() ||
                std::memcmp(raw.constData() + first, delimiter.constData(), size_t(delimiter.size())))
                continue;
            int p = first + delimiter.size(), finish = withoutBreak(first, pos);
            bool closing = p + 2 <= finish && raw[p] == '-' && raw[p + 1] == '-';
            if (closing)
                p += 2;
            while (p < finish && (raw[p] == ' ' || raw[p] == '\t'))
                ++p;
            if (p != finish)
                continue;
            if (previous >= 0)
                part(previous, first, depth + 1, false, related);
            if (closing) {
                if (previous < 0 && !partial)
                    fail("MIME 分隔符顺序无效");
                return;
            }
            previous = pos;
        }
        if (!partial)
            fail("MIME 多段邮件缺少结束分隔符");
        // A TOP-style preview can end between any two lines. Only decode the
        // current part if at least one complete header/body separator exists.
        if (previous >= 0 && previous < end) {
            for (int p = previous; p < end;) {
                int next = nextLine(raw, p, end);
                if (withoutBreak(p, next) == p) {
                    part(previous, end, depth + 1, true, related);
                    break;
                }
                p = next;
            }
        }
    }
    void part(int start, int end, int depth, bool partial, bool related) {
        if (++nodes > maxParts || depth > maxDepth)
            fail("MIME 层数或部分数量过多");
        int p = start;
        auto fields = headers(p, end, depth == 0, partial);
        if (!depth)
            metadata(fields, p);
        MediaType type(fields.value("content-type", "text/plain"));
        MediaType disposition(fields.value("content-disposition"));
        auto encoding = fields.value("content-transfer-encoding", "7bit").trimmed().toLower();
        if (type.name.startsWith("multipart/")) {
            multipart(p, end, depth, partial, type, related || type.name == "multipart/related");
            return;
        }
        if (depth && !partial)
            end = withoutBreak(p, end);
        auto payload = raw.mid(p, end - p);
        QByteArray bytes;
        if (encoding == "base64") {
            if (!base64(payload, bytes, partial))
                fail("邮件 Base64 数据无效");
        } else if (encoding == "quoted-printable") {
            if (!quotedPrintable(payload, bytes, false, partial))
                fail("邮件 quoted-printable 数据无效");
        } else if (encoding == "7bit" || encoding == "8bit" || encoding == "binary" || encoding.isEmpty())
            bytes = payload;
        else
            fail("不支持该邮件传输编码");
        auto filename = leaf(disposition.parameter("filename"));
        auto name = leaf(type.parameter("name"));
        const bool body = type.name == "text/plain" || type.name == "text/html";
        if (body && filename.isEmpty() && name.isEmpty() && disposition.name != "attachment") {
            auto text = decoded(bytes, type.params.value("charset"));
            QString &target = type.name == "text/html" ? message->html : message->plain;
            if (!target.isEmpty() && !text.isEmpty())
                target += "\r\n";
            target += text;
            return;
        }
        // Never expose a partial attachment as if it were the complete file.
        if (partial)
            return;
        auto cid = leaf(idText(fields.value("content-id")));
        if (filename.isEmpty())
            filename = name;
        if (name.isEmpty())
            name = filename.isEmpty() ? cid : filename;
        bool embedded = disposition.name == "inline" ||
                        (disposition.name != "attachment" && (related || !cid.isEmpty()));
        message->parts.append({QString::fromLatin1(type.name), filename, QString::fromLatin1(encoding),
                               name, std::move(bytes), embedded});
    }

public:
    explicit Reader(QByteArray data) : raw(std::move(data)) {}
    Mail parse(bool partial = false) {
        if (raw.isEmpty() || raw.size() > maxBytes)
            fail("邮件为空或超过 16 MiB");
        message->raw = raw;
        int start = raw.startsWith("\xef\xbb\xbf") ? 3 : 0;
        part(start, raw.size(), 0, partial, false);
        return message;
    }
};
inline Mail preview(const Mail &source, int lines) {
    if (lines == -1)
        return source;
    if (lines < 0)
        fail("邮件正文行数不能为负");
    int end = source->bodyStart;
    while (lines > 0 && end < source->raw.size()) {
        end = nextLine(source->raw, end, source->raw.size());
        --lines;
    }
    if (end == source->raw.size())
        return source;
    auto raw = source->raw.left(end);
    return Reader(raw).parse(true);
}
} // namespace e::rt::mail
