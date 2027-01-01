#include "../ir_types.hpp"
#include "../rt_array.hpp"
#include "dates.hpp"
#include <cstring>

using namespace e::rt;
namespace {
namespace type = e::ir;
QStringList tokens{QStringLiteral("\x60"), "~", "~", "%"};
QString blobText(Object *o) {
    const auto data = bytes(o);
    QString result = QString("字节集:%1{").arg(data.size());
    int limit = qMin(65536, data.size());
    for (int i = 0; i < limit; ++i) {
        if (i)
            result += ',';
        result += QString::number(uchar(data.at(i)));
    }
    if (limit < data.size())
        result += ",...";
    return result + '}';
}
template <class T> T unpack(const Array::Slot &slot) {
    T value;
    std::memcpy(&value, &slot, sizeof(T));
    return value;
}
QString part(const Array::Slot &s, int kind, bool quote) {
    switch (kind) {
        case type::Text:
            return quote ? "“" + str(s.object) + "”" : str(s.object);
        case type::Binary:
            return blobText(s.object);
        case type::Bool:
            return (s.value & 1) ? "真" : "假";
        case type::Byte:
            return QString::number(uchar(s.value));
        case type::Short:
            return QString::number(qint16(s.value));
        case type::Int:
            return QString::number(qint32(s.value));
        case type::Long:
            return QString::number(qlonglong(s.value));
        case type::Float:
            return QString::number(unpack<float>(s), 'g', 7);
        case type::Real:
            return QString::number(unpack<double>(s), 'g', 15);
        case type::Date:
            return dateText(civil(unpack<double>(s)));
        default:
            return {};
    }
}
QString format(const QString &pattern, const QStringList &args) {
    QString out;
    bool open = true;
    int next = 0;
    for (int i = 0; i < pattern.size();) {
        auto match = [&](int field) {
            auto &s = tokens[field];
            if (s.isEmpty() || pattern.midRef(i, s.size()) != s)
                return false;
            i += s.size();
            return true;
        };
        if (match(0))
            out += QChar('"');
        else if ((tokens[1] != tokens[2] || open) && match(1)) {
            out += "“";
            open = false;
        } else if (match(2)) {
            out += "”";
            open = true;
        } else if (match(3)) {
            auto ch = i < pattern.size() ? pattern.at(i) : QChar{};
            if (ch == 'n' || ch == 'N') {
                out += ch == 'n' ? "\r\n" : "\r\n\r\n";
                ++i;
            } else if (next < args.size() && QString("sdiftT").contains(ch)) {
                auto &value = args[next++];
                if (ch == 't')
                    out += '"' + value + '"';
                else if (ch == 'T')
                    out += "“" + value + "”";
                else
                    out += value;
                ++i;
            } else
                out += tokens[3];
        } else
            out += pattern.at(i++);
    }
    return out;
}
} // namespace
extern "C" {
Object *e_spec_text(i32 write, i32 count, const i32 *kinds, Object *const *values) {
    QStringList parts;
    for (int i = 0; i < count; ++i) {
        if (kinds[i] >= 256) {
            auto array = static_cast<Array *>(values[i]);
            QStringList dims, items;
            bool flatten = i > 0 && !write;
            if (array) {
                for (auto n : array->dims)
                    dims << QString::number(n);
                for (auto &v : array->data) {
                    if (items.size() >= 65536) {
                        items << "...";
                        break;
                    }
                    items << part(v, kinds[i] - 256, !flatten);
                }
            }
            if (flatten)
                parts << items;
            else
                parts << "数组:" + dims.join(',') + "{" + items.join(',') + "}";
        } else if (kinds[i] == type::Binary)
            parts << blobText(values[i]);
        else if (write && kinds[i] == type::Text)
            parts << "“" + str(values[i]) + "”";
        else
            parts << str(values[i]);
    }
    return text(write ? parts.join(" | ") : format(parts.value(0), parts.mid(1)));
}
i32 e_spec_set(Object *a, Object *b, Object *c, Object *d) {
    const QStringList next{str(a), str(b), str(c), str(d)};
    for (const auto &v : next)
        if (ansi(v).size() > 10)
            return 0;
    if (!next[0].isEmpty() && (next[0] == next[1] || next[0] == next[2]))
        return 0;
    tokens = next;
    return 1;
}
void e_spec_get(Object **a, Object **b, Object **c, Object **d) {
    int i = 0;
    for (auto dest : {a, b, c, d})
        replace(dest, tokens[i++]);
}
void e_spec_delay(i32 millis) {
    if (millis <= 0)
        return;
    if (!QCoreApplication::instance()) {
        QThread::msleep(millis);
        return;
    }
    QEventLoop loop;
    QTimer::singleShot(millis, &loop, &QEventLoop::quit);
    loop.exec();
}
}
