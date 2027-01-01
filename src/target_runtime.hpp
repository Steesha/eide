#pragma once
#include "preprocessor.hpp"
#include <QCoreApplication>

namespace e {
inline QDir runtimeDirectory(const MacroTarget &target) {
    auto dir = QCoreApplication::applicationDirPath();
    if (target.name() == MacroTarget::host().name())
        return QDir(dir);
    auto targets = qEnvironmentVariable("ECC_TARGETS_DIR");
    if (targets.isEmpty()) {
        targets = dir + "/targets";
#ifdef Q_OS_MACOS
        // The developer bundle and CLI share one local cross SDK. Do not
        // copy platform SDKs into an application bundle for redistribution.
        if (dir.endsWith(".app/Contents/MacOS") && !QDir(targets).exists(target.name())) {
            auto build = QDir::cleanPath(dir + "/../../../targets");
            if (QDir(build).exists(target.name()))
                targets = build;
        }
#endif
    }
    return QDir(targets + "/" + target.name());
}
} // namespace e
