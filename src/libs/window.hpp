#pragma once
#include "events.hpp"

namespace e::rt {
class Window final : public QWidget {
    QMenuBar *bar = nullptr;
    QWidget *body;
    bool closing = false;
    void resizeEvent(QResizeEvent *) override;
    void closeEvent(QCloseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

public:
    explicit Window(const QJsonObject &form);
    QWidget *client() const { return body; }
    QMap<QString, QObject *> menus(const QJsonArray &controls);
    std::function<void()> retired;
    void layoutBody();
};
void checkMenu(QAction *action, bool value);
} // namespace e::rt
