#pragma once
#include <QtWidgets>
#include <functional>
#include <memory>
#include "libs/window.hpp"
#include "libs/dispatch.hpp"

namespace e::rt::desktop {
inline QColor color(int value) {
    return QColor(value & 255, (value >> 8) & 255, (value >> 16) & 255);
}
inline int colorValue(QColor c) {
    return c.red() + (c.green() << 8) + (c.blue() << 16);
}
class ColorButton final : public QPushButton {
public:
    explicit ColorButton(QWidget *parent) : QPushButton(parent) {
        QObject::connect(this, &QAbstractButton::clicked, this, [this] {
            auto choice = QColorDialog::getColor(color(value), this);
            if (choice.isValid())
                set(colorValue(choice));
        });
        set(0);
    }
    int value = -1;
    std::function<void()> changed;
    void set(int n) {
        if (n == value)
            return;
        value = n;
        setStyleSheet("background-color: " + color(value).name());
        if (changed)
            changed();
    }
};
struct Interface {
    std::unique_ptr<QApplication> app;
    QMap<QString, Window *> forms;
    QMap<QString, QJsonObject> designs;
    QMap<QString, QString> parentNames;
    struct Design {
        QJsonObject attrs;
        QString parent;
        int page = 0;
        bool temporary = false;
    };
    QMap<QString, Design> controls;
    QMap<QString, QStringList> order, declared;
    QMap<i32, QStringList> searches;
    i32 nextSearch = 0;
    Dispatch dispatch;
    quint64 copies = 0;
    void registerWindow(const QString &window, const QJsonObject &form);
    void forget(const QString &name);

    QMap<QString, QEventLoop *> loops;
    bool started = false;
    QMap<QString, QObject *> items;
    QString start;
    QStringList options;
    QMap<QObject *, Events *> events;
    void finish();
    QWidget *activeForm() const;
    QObject *get(const QString &name);
    void retire(const QString &name);
    QString read(const QString &name, const QString &key);
    void write(const QString &name, const QString &key, const QString &s);

private:
    void changeMode(const QString &name, QWidget *old, bool multiline);
};

extern Interface ui;
} // namespace e::rt::desktop
