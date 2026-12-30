#pragma once
#include "preprocessor.hpp"
#include <QCoreApplication>

namespace e {
inline QDir runtimeDirectory(const MacroTarget &target) {
    auto dir=QCoreApplication::applicationDirPath();
    if(target.name()==MacroTarget::host().name()) return QDir(dir);
    return QDir(qEnvironmentVariable("ECC_TARGETS_DIR",dir+"/targets")+"/"+target.name());
}
}
