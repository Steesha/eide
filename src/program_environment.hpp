#pragma once
#include "target_runtime.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QProcessEnvironment>

namespace e {
// Generated programs run outside the IDE directory. Make the installed
// runtime available to that child only, including its Qt platform plugin.
inline QProcessEnvironment programEnvironment(const MacroTarget &target = MacroTarget::host()) {
    auto env = QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    const auto root = runtimeDirectory(target);
    if (root.exists("Qt5Core.dll") || root.exists("Qt5Cored.dll")) {
        const auto path = QDir::toNativeSeparators(root.absolutePath());
        for (auto key : {"PATH", "QT_PLUGIN_PATH"}) {
            auto current = env.value(key);
            env.insert(key, current.isEmpty() ? path : path + ";" + current);
        }
    }
#else
    Q_UNUSED(target)
#endif
    return env;
}
} // namespace e
