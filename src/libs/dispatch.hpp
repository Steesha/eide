#pragma once
#include "events.hpp"
#include "../rt.hpp"

namespace e::rt {
// A generated procedure receives only its arguments. Keep the initiating
// control as a separate, reentrant context while following event transfers.
class Dispatch {
    QMap<QString, QByteArray> names;
    QMap<QString, QString> redirects;
    QMap<QString, QSet<QString>> bound;
    QString source;
    int depth = 0;
    QString receiver(const QString &from) const {
        auto key = from;
        int remaining = redirects.size();
        while (remaining-- && redirects.contains(key))
            key = redirects.value(key);
        return key;
    }

public:
    QMap<QString, QMap<QString, EventFunction>> handlers;
    const char *identity(const QString &key) {
        auto &value = names[key];
        if (value.isEmpty())
            value = key.toUtf8();
        return value.constData();
    }
    const char *current() {
        if (source.isEmpty())
            error("取事件组件必须用于事件处理程序");
        return identity(source);
    }
    bool redirect(const QString &key, const QString &target) {
        if (target.isEmpty() || target == key)
            redirects.remove(key);
        else {
            auto p = target;
            while (!p.isEmpty()) {
                if (p == key)
                    return false;
                p = redirects.value(p);
            }
            redirects[key] = target;
        }
        return true;
    }
    void reset(const QString &window) {
        for (auto it = redirects.begin(); it != redirects.end();) {
            if (it.key().section('.', 0, 0) == window)
                it = redirects.erase(it);
            else
                ++it;
        }
    }
    void forget(const QString &key, bool temporary) {
        bound.remove(key);
        if (temporary)
            redirects.remove(key);
    }
    QStringList events(const QString &key) const { return handlers.value(receiver(key)).keys(); }
    bool has(const QString &key, const QString &event) const {
        return handlers.value(receiver(key)).contains(event);
    }
    int invoke(const QString &key, const QString &event, QVariantList *args) {
        auto fn = handlers.value(receiver(key)).value(event);
        if (!fn)
            return -1;
        if (depth >= 256)
            error("窗口事件嵌套过深");
        QScopedValueRollback<int> active(depth, depth + 1);
        QScopedValueRollback<QString> owner(source, key);
        return fn(args);
    }
    template <class Connect> void attach(const QString &key, Connect connect) {
        for (auto &event : events(key)) {
            if (bound[key].contains(event))
                continue;
            bound[key].insert(event);
            connect(key, event,
                    [this, key, event](QVariantList *args) { return invoke(key, event, args); });
        }
    }
};
} // namespace e::rt
