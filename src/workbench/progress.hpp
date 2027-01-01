#pragma once
#include "workbench.hpp"
#include <atomic>
#include <future>

namespace e::ide {
// Only the value data is built off-thread. Keep the editor, native dialogs
// and the application's event loop on the GUI thread, including on first launch.
template <class Task>
auto background(Workbench *window, const Str &title, const Str &file, const QStringList &steps, Task task) {
    using namespace std::chrono;
    std::atomic<int> stage{0};
    auto pending = std::async(std::launch::async, [&] { return task(stage); });
    if (pending.wait_for(milliseconds(180)) != std::future_status::ready) {
        struct Progress final : QDialog {
            using QDialog::QDialog;
            void reject() override {} // No cancellation point while decoding a legacy section.
        } dialog(window, Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint);
        dialog.setObjectName("projectProgress");
        dialog.setWindowTitle(title);
        auto layout = new QVBoxLayout(&dialog);
        auto label = new QLabel;
        label->setTextFormat(Qt::PlainText);
        layout->addWidget(label);
        auto bar = new QProgressBar;
        bar->setMinimumWidth(340);
        bar->setRange(0, steps.size() + 1);
        bar->setTextVisible(false);
        layout->addWidget(bar);
        const auto name = label->fontMetrics().elidedText(QFileInfo(file).fileName(), Qt::ElideMiddle, 320);
        auto update = [&] {
            const int index = stage.load();
            label->setText(steps.at(index) + "    " + name);
            bar->setValue(index + 1);
        };
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &dialog, [&] {
            if (pending.wait_for(milliseconds(0)) == std::future_status::ready) {
                bar->setValue(bar->maximum());
                dialog.accept();
            } else
                update();
        });
        update();
        timer.start(40);
        dialog.exec();
    }
    return pending.get();
}
} // namespace e::ide
