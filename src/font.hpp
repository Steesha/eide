#pragma once
#include <QStringList>

namespace e {
// Core data type 4. These member indices are also used by older documents.
inline const QStringList fontFields{"角度", "加粗", "倾斜", "删除线", "下划线", "字体大小", "字体名称"};
inline const QStringList fontTypes{"整数型", "逻辑型", "逻辑型", "逻辑型", "逻辑型", "整数型", "文本型"};
} // namespace e
