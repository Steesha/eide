#pragma once
#include <QString>
#include <QVector>

namespace e::ide {
struct CommandBranch {
    QString command;
    int line;
};

// A branch may implement several names. Keep duplicates so the caller can
// reject an ambiguous definition rather than silently choose the last one.
QVector<CommandBranch> commandBranches(const QString &source);
} // namespace e::ide
