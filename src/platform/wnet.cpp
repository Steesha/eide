#include "../rt.hpp"
#ifdef Q_OS_WIN
#include <windows.h>
#include <winnetwk.h>
#endif

namespace e::rt::wnet {
namespace {
struct Paths final : NativeObject {
    QString error;
    Paths *clone() const override { return new Paths(*this); }
    Object *failed(QString reason) {
        error = std::move(reason);
        return text("");
    }
};

// Only the exact two ASCII bytes of a drive label can reach Windows.
// In particular no path, host, share or device syntax goes to the API.
Object *mapped(Paths *paths, const QByteArray &drive) {
    if (drive.size() != 2 || drive.at(1) != ':' ||
        !((drive.at(0) >= 'A' && drive.at(0) <= 'Z') || (drive.at(0) >= 'a' && drive.at(0) <= 'z')))
        return paths->failed("请明确指定单个驱动器名称，例如 X:");
#ifdef Q_OS_WIN
    const auto letter = drive.at(0);
    const wchar_t local[]{wchar_t(letter >= 'a' ? letter - 'a' + 'A' : letter), L':', 0};
    QVector<wchar_t> result(32768, 0);
    DWORD length = DWORD(result.size());
    auto status = WNetGetConnectionW(local, result.data(), &length);
    if (status != NO_ERROR) {
        switch (status) {
            case ERROR_NOT_CONNECTED:
                return paths->failed("该盘符没有现有的网络映射");
            case ERROR_CONNECTION_UNAVAIL:
                return paths->failed("此盘符的现有映射当前不可用");
            case ERROR_BAD_DEVICE:
                return paths->failed("指定的驱动器名称无效");
            case ERROR_MORE_DATA:
                return paths->failed("该盘符的资源名称过长");
            default:
                return paths->failed("无法读取该盘符的本地映射，Windows 错误码 " + QString::number(status));
        }
    }
    auto n = result.indexOf(0);
    if (n < 0)
        return paths->failed("本地映射名称过长");
    auto root = QString::fromWCharArray(result.constData(), n).replace('/', '\\');
    while (root.endsWith('\\'))
        root.chop(1);
    if (!root.startsWith("\\\\") || root.startsWith("\\\\?\\") || root.startsWith("\\\\.\\") ||
        root.section('\\', 2, 2).isEmpty() || root.section('\\', 3, 3).isEmpty())
        return paths->failed("现有映射没有提供有效的 UNC 资源名");
    paths->error.clear();
    return text(root);
#else
    return paths->failed("仅 Windows 支持查询本机已映射的盘符。已有 UNC 文本可使用拆分资源路径。");
#endif
}
} // namespace

extern "C" {
Object *e_wnet_new() {
    return new Paths;
}
Object *e_wnet_drive(Paths *paths, Object *drive) {
    return mapped(paths, bytes(drive));
}
Object *e_wnet_path(Paths *paths, Object *name) {
    const auto raw = bytes(name);
    if (raw.isEmpty() || raw.size() > 4 * 32767 || raw.contains('\0'))
        return paths->failed("路径为空、过长或包含空字符");
    auto path = QString::fromUtf8(raw.constData(), raw.size());
    if (path.size() > 32767 || path.toUtf8() != raw)
        return paths->failed("路径过长或编码无效");
    // Normalize as Unicode. A backslash may itself be the second byte of a
    // legacy Chinese character when the text is represented as GBK.
    path.replace('/', '\\');
    for (QChar ch : path) {
        if (ch.unicode() < 32 || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|')
            return paths->failed("路径中含有无效字符");
    }
    paths->error.clear();
    return text(path);
}
Object *e_wnet_error(Paths *paths) {
    return text(paths->error);
}
i32 e_wnet_fail(Paths *paths, Object *description) {
    paths->error = str(description);
    return 0;
}
}
} // namespace e::rt::wnet
