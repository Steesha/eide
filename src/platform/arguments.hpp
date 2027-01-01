#pragma once
#include <QCoreApplication>
#include <QStringList>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shellapi.h>
#endif

namespace e {
#ifdef Q_OS_WIN
// Use the same UTF-16 input before launching a program and inside it. A
// narrow CRT argv can lose characters before conversion to QString.
inline QStringList windowsArguments() {
    QStringList args;
    int count = 0;
    if (auto wide = CommandLineToArgvW(GetCommandLineW(), &count)) {
        args.reserve(count);
        for (int i = 0; i < count; ++i)
            args.append(QString::fromWCharArray(wide[i]));
        LocalFree(wide);
    }
    return args;
}
#endif
inline QStringList applicationArguments() {
    const auto args = QCoreApplication::arguments();
#ifdef Q_OS_WIN
    const auto wide = windowsArguments();
    // Preserve Qt's removal of its own switches, e.g. -platform, instead
    // of exposing them to the program or treating them as project names.
    if (wide.size() == args.size())
        return wide;
#endif
    return args;
}
} // namespace e
