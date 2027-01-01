#pragma once
#include <QGuiApplication>

namespace e {
// Qt 5 reads these settings while constructing the application. Use the
// same logical coordinates for the IDE, form previews and compiled forms.
inline void configureDisplay() {
#ifdef Q_OS_WIN
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
    QGuiApplication::setHighDpiScaleFactorRoundingPolicy(Qt::HighDpiScaleFactorRoundingPolicy::PassThrough);
#endif
}
} // namespace e
