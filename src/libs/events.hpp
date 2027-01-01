#pragma once
#include <QtWidgets>
#include <functional>
#include <cstdint>
namespace e::rt {
int virtualKey(int code);
using EventFunction = std::int32_t (*)(QVariantList *);
using EventHandler = std::function<std::int32_t(QVariantList *)>;
class Events final : public QObject {
    QMap<QString, EventHandler> handlers;
    bool first = true, painting = false;
    QWidget *owner;
    bool eventFilter(QObject *obj, QEvent *event) override;

public:
    explicit Events(QWidget *w);
    void bind(const QString &key, EventHandler handler);
    int invoke(const QString &key, QVariantList values = {}) const;
};
} // namespace e::rt
