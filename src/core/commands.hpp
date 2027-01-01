#pragma once
#include "library.hpp"

namespace e::core {
const QStringList &commandNames();
const QVector<int> &commandGroups();
void applySignatures(Library &library);
} // namespace e::core
