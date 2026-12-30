#pragma once
#include <QCoreApplication>
#include <QDir>
#include <QProcessEnvironment>

namespace e {
// Generated programs run outside the IDE directory. Make the installed
// runtime available to that child only, including its Qt platform plugin.
inline QProcessEnvironment programEnvironment() {
    auto env=QProcessEnvironment::systemEnvironment();
#ifdef Q_OS_WIN
    const QDir root(QCoreApplication::applicationDirPath());
    if(root.exists("Qt5Core.dll") || root.exists("Qt5Cored.dll")) {
        const auto path=QDir::toNativeSeparators(root.absolutePath());
        for(auto key:{"PATH","QT_PLUGIN_PATH"}) {
            auto current=env.value(key);
            env.insert(key,current.isEmpty()?path:path+";"+current);
        }
    }
#endif
    return env;
}
}
