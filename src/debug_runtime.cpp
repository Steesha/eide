#include "rt_record.hpp"
#include "ir_types.hpp"
#include "libs/dates.hpp"
#include <QLocalSocket>
#include <cstring>
#include <memory>

// Linked only when compiling with --debug. This transport is independent
// from the program's stdout, stderr, and stdin.
using namespace e::rt;
namespace {
namespace ir = e::ir;
using Json = QJsonObject;
using List = QJsonArray;
using Str = QString;
struct Variable {
    Str name, scope;
    int type, element;
    const void *address;
    bool present = true;
    Str unit;
};
struct Frame {
    Str file, unit, name;
    int line = 0;
    QVector<Variable> variables;
};
template <class T> T readValue(const void *p) {
    T t{};
    if (p)
        std::memcpy(&t, p, sizeof t);
    return t;
}
struct Inspector {
    const Json &types;
    int budget = 4096;
    Str name(int id) const { return types.value(Str::number(id)).toObject()["name"].toString(); }
    Json variable(const Variable &v, int depth = 0) {
        --budget;
        auto type = v.type == ir::Array ? name(v.element) + "[]" : name(v.type);
        Json entry{{"name", v.name}, {"scope", v.scope}, {"type", type}};
        auto p = v.address;
        Str value;
        List children;
        if (!v.present)
            value = "〈参数省略〉";
        else if (!p)
            value = "〈空〉";
        else
            switch (v.type) {
                case ir::Byte:
                    value = Str::number(readValue<quint8>(p));
                    break;
                case ir::Short:
                    value = Str::number(readValue<qint16>(p));
                    break;
                case ir::Int:
                    value = Str::number(readValue<i32>(p));
                    break;
                case ir::Long:
                    value = Str::number(qlonglong(readValue<i64>(p)));
                    break;
                case ir::Float:
                    value = Str::number(readValue<float>(p), 'g', 8);
                    break;
                case ir::Real:
                    value = Str::number(readValue<double>(p), 'g', 15);
                    break;
                case ir::Date:
                    value = dateText(civil(readValue<double>(p)));
                    break;
                case ir::Bool:
                    value = readValue<quint8>(p) ? "真" : "假";
                    break;
                case ir::Pointer:
                    value = readValue<void *>(p) ? "〈已指定〉" : "〈空〉";
                    break;
                case ir::Widget: {
                    auto control = readValue<const char *>(p);
                    value = control ? Str::fromUtf8(control) : "〈空〉";
                    break;
                }
                case ir::Text: {
                    auto s = bytes(readValue<Object *>(p));
                    value = "“" + Str::fromUtf8(s.left(1024)) + (s.size() > 1024 ? "…”" : "”");
                    break;
                }
                case ir::Binary: {
                    auto b = bytes(readValue<Object *>(p));
                    value =
                        Str("%1 字节  ").arg(b.size()) + Str::fromLatin1(b.left(32).toHex(' ').toUpper());
                    if (b.size() > 32)
                        value += " …";
                    break;
                }
                case ir::Array: {
                    auto a = readValue<Array *>(p);
                    if (!a) {
                        value = "〈空〉";
                        break;
                    }
                    QStringList dims;
                    for (int n : a->dims)
                        dims << Str::number(n);
                    value = "[" + dims.join(", ") + "]";
                    if (depth >= 4)
                        break;
                    for (int i = 0; i < int(a->data.size()) && i < 128 && budget > 0; ++i) {
                        int pos = i;
                        Str slot;
                        for (auto d = a->dims.crbegin(); d != a->dims.crend(); ++d) {
                            if (!*d)
                                break;
                            slot.prepend("[" + Str::number(1 + pos % *d) + "]");
                            pos /= *d;
                        }
                        children.append(
                            variable({slot, "数组成员", v.element, 0, &a->data[i], true, {}}, depth + 1));
                    }
                    if (children.size() < int(a->data.size()))
                        value += "  …";
                    break;
                }
                default: {
                    auto object = readValue<Object *>(p);
                    value = object ? "〈" + type + "〉" : "〈空〉";
                    if (v.type < int(ir::Named) || !object || depth >= 4)
                        break;
                    auto record = static_cast<Record *>(object);
                    auto fields = types.value(Str::number(v.type)).toObject()["fields"].toArray();
                    int count = qMin(fields.size(), int(record->fields.size()));
                    for (int i = 0; i < count && budget > 0; ++i) {
                        auto field = fields[i].toObject();
                        children.append(variable({field["name"].toString(),
                                                  "成员",
                                                  field["type"].toInt(),
                                                  field["element"].toInt(),
                                                  &record->fields[i],
                                                  true,
                                                  {}},
                                                 depth + 1));
                    }
                    break;
                }
            }
        entry["value"] = value;
        if (!children.isEmpty())
            entry["children"] = children;
        return entry;
    }
};
struct Session {
    int count;
    std::unique_ptr<QCoreApplication> console;
    QLocalSocket pipe;
    Json types;
    QMap<Str, QSet<int>> breaks;
    QVector<Frame> stack;
    QVector<Variable> globals;
    QElapsedTimer heartbeat;
    int depth = -1;
    bool interrupt = false;
    Session(int argc, char **argv, const char *layout, const Str &endpoint)
        : count(argc), console(QCoreApplication::instance() ? nullptr : new QCoreApplication(count, argv)),
          types(QJsonDocument::fromJson(layout).object()) {
        pipe.connectToServer(endpoint);
        if (!pipe.waitForConnected(3000))
            return;
        if (send({{"op", "hello"}}))
            receive(true);
        heartbeat.start();
    }
    bool connected() const { return pipe.state() == QLocalSocket::ConnectedState; }
    bool send(const Json &message) {
        if (!connected())
            return false;
        auto data = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
        if (pipe.write(data) != data.size())
            return false;
        pipe.flush();
        while (pipe.bytesToWrite())
            if (!pipe.waitForBytesWritten(5000))
                return false;
        return true;
    }
    Json receive(bool blocking) {
        while (connected()) {
            if (!pipe.canReadLine()) {
                if (!pipe.waitForReadyRead(blocking ? -1 : 0))
                    break;
                if (!pipe.canReadLine()) {
                    if (pipe.bytesAvailable() > 4 * 1024 * 1024) {
                        pipe.abort();
                        break;
                    }
                    continue;
                }
            }
            auto message = QJsonDocument::fromJson(pipe.readLine()).object();
            auto op = message["op"].toString();
            if (message.contains("files")) {
                breaks.clear();
                auto files = message["files"].toObject();
                for (auto it = files.begin(); it != files.end(); ++it)
                    for (auto line : it->toArray())
                        breaks[it.key()].insert(line.toInt());
            }
            if (op == "update")
                continue;
            if (op == "pause") {
                interrupt = true;
                continue;
            }
            if (op == "input")
                return message;
            if (op == "run" || op == "into" || op == "over" || op == "out") {
                depth = op == "run"    ? -1
                        : op == "into" ? INT_MAX
                        : op == "over" ? qMax(1, stack.size())
                                       : stack.size() - 1;
                interrupt = false;
                return message;
            }
        }
        return {};
    }
    void stop(const Str &reason) {
        if (!connected() || stack.isEmpty())
            return;
        List frames, shared;
        Inspector inspector{types};
        for (int i = stack.size() - 1; i >= 0 && frames.size() < 256; --i) {
            auto &f = stack[i];
            List values;
            for (auto &v : f.variables) {
                if (inspector.budget <= 0)
                    break;
                values.append(inspector.variable(v));
            }
            frames.append(Json{{"file", f.file},
                               {"line", f.line},
                               {"name", f.name},
                               {"unit", f.unit},
                               {"locals", values}});
        }
        for (auto &v : globals) {
            if (inspector.budget <= 0)
                break;
            auto value = inspector.variable(v);
            value["unit"] = v.unit;
            shared.append(value);
        }
        if (send({{"op", "stop"}, {"reason", reason}, {"frames", frames}, {"globals", shared}}))
            receive(true);
        heartbeat.restart();
    }
    void line(int n) {
        if (stack.isEmpty() || !connected())
            return;
        auto &frame = stack.last();
        frame.line = n;
        if (heartbeat.elapsed() > 25) {
            if (pipe.bytesAvailable() || pipe.waitForReadyRead(0))
                receive(false);
            heartbeat.restart();
        }
        const auto it = breaks.constFind(frame.file);
        if (interrupt)
            stop("暂停");
        else if (it != breaks.cend() && it->contains(n))
            stop("断点");
        else if (depth >= stack.size())
            stop("单步");
    }
};
// Only the thread that opened the debugger owns its QLocalSocket and
// call stack. A callback on another thread must never push/pop its frames
// or wait for a debug command on the main thread's socket.
thread_local Session *active = nullptr;
} // namespace
extern "C" {
Object *e_console_input(i32 echo);
void e_trace_end() {
    auto session = active;
    active = nullptr;
    delete session;
}
void e_trace_init(i32 count, char **argv, const char *layout) {
    auto endpoint = qEnvironmentVariable("ECC_DEBUG_PIPE");
    if (endpoint.isEmpty())
        return;
    qunsetenv("ECC_DEBUG_PIPE");
    active = new Session(count, argv, layout, endpoint);
    std::atexit(e_trace_end);
}
void e_trace_global(const char *unit, const char *name, i32 type, i32 element, const void *p) {
    if (active)
        active->globals.append({name, *unit ? "程序集变量" : "全局变量", type, element, p, true, unit});
}
void e_trace_enter(const char *file, const char *unit, const char *name, i32 line) {
    if (active)
        active->stack.append({file, unit, name, line, {}});
}
void e_trace_bind(const char *name, const char *scope, i32 type, i32 element, const void *p, i32 present) {
    if (active && !active->stack.isEmpty())
        active->stack.last().variables.append({name, scope, type, element, p, bool(present), {}});
}
void e_trace_leave() {
    if (active && !active->stack.isEmpty())
        active->stack.removeLast();
}
void e_trace_line(i32 line) {
    if (active)
        active->line(line);
}
void e_trace_break(i32 condition, i32 check) {
    if (active && condition)
        active->stop(check ? "检查条件未成立" : "暂停");
}
Object *e_trace_input(i32 echo) {
    if (!active || !active->connected())
        return e_console_input(echo);
    if (!active->send({{"op", "input"}, {"echo", bool(echo)}}))
        return text("");
    return text(active->receive(true)["value"].toString().left(2048));
}
} // extern "C"
