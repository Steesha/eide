#include "../rt_array.hpp"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace e::rt;
extern "C" i32 e_testing();
namespace {
bool valid(const QString &key) {
    return !key.isEmpty() && key.size() <= 16383 && !key.contains('=') && !key.contains(QChar::Null);
}
// As with the application preferences, --ecc-test must never change the
// desktop's settings. Keep its user and machine scopes separate.
QMutex testLock;
QProcessEnvironment testEnvironment[2];

#ifdef Q_OS_WIN
struct Scope {
    HKEY h = nullptr;
    Scope(bool user, REGSAM mode) {
        const auto path =
            user ? L"Environment" : L"SYSTEM\\CurrentControlSet\\Control\\Session Manager\\Environment";
        if (RegOpenKeyExW(user ? HKEY_CURRENT_USER : HKEY_LOCAL_MACHINE, path, 0, mode, &h) !=
            ERROR_SUCCESS)
            h = nullptr;
    }
    ~Scope() {
        if (h)
            RegCloseKey(h);
    }
    Q_DISABLE_COPY(Scope)
};
const wchar_t *wide(const QString &s) {
    return reinterpret_cast<const wchar_t *>(s.utf16());
}
QString entry(HKEY h, const QString &key) {
    // Read the stored spelling of expandable strings. The process which
    // ultimately uses the setting may have different substitutions.
    constexpr DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND;
    DWORD size = 0;
    if (!h || RegGetValueW(h, nullptr, wide(key), flags, nullptr, nullptr, &size) != ERROR_SUCCESS ||
        size % sizeof(wchar_t) || size > 32768 * sizeof(wchar_t))
        return {};
    std::vector<wchar_t> value(size / sizeof(wchar_t) + 1);
    size = DWORD(value.size() * sizeof(wchar_t));
    if (RegGetValueW(h, nullptr, wide(key), flags, nullptr, value.data(), &size) != ERROR_SUCCESS)
        return {};
    return QString::fromWCharArray(value.data());
}
#endif

bool change(bool user, const QString &key, const QString *value) {
    if (!valid(key) || (value && (value->size() > 32766 || value->contains(QChar::Null))))
        return false;
    if (e_testing()) {
        QMutexLocker lock(&testLock);
        auto &scope = testEnvironment[user];
        if (value)
            scope.insert(key, *value);
        else if (scope.contains(key))
            scope.remove(key);
        else
            return false;
        return true;
    }
#ifdef Q_OS_WIN
    Scope scope(user, KEY_SET_VALUE);
    if (!scope.h)
        return false;
    if (value) {
        const auto type = value->contains('%') ? REG_EXPAND_SZ : REG_SZ;
        if (RegSetValueExW(scope.h, wide(key), 0, type, reinterpret_cast<const BYTE *>(value->utf16()),
                           DWORD((value->size() + 1) * sizeof(wchar_t))) != ERROR_SUCCESS)
            return false;
    } else if (RegDeleteValueW(scope.h, wide(key)) != ERROR_SUCCESS)
        return false;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, LPARAM(L"Environment"), SMTO_ABORTIFHUNG, 250,
                        nullptr);
    return true;
#else
    return false;
#endif
}
} // namespace

extern "C" {
Object *e_setting_env_read(i32 user, Object *name) {
    const auto key = str(name);
    if (!valid(key))
        return text("");
    if (e_testing()) {
        QMutexLocker lock(&testLock);
        return text(testEnvironment[user != 0].value(key));
    }
#ifdef Q_OS_WIN
    Scope scope(user != 0, KEY_QUERY_VALUE);
    return text(entry(scope.h, key));
#else
    return text("");
#endif
}
i32 e_setting_env_write(i32 user, Object *name, Object *value) {
    const auto data = str(value);
    return change(user != 0, str(name), &data);
}
i32 e_setting_env_remove(i32 user, Object *name) {
    return change(user != 0, str(name), nullptr);
}
Object *e_setting_env_list(i32 user, bool *success) {
    *success = false;
    if (e_testing()) {
        QMutexLocker lock(&testLock);
        *success = true;
        return stringArray(testEnvironment[user != 0].toStringList());
    }
    QStringList values;
#ifdef Q_OS_WIN
    Scope scope(user != 0, KEY_QUERY_VALUE);
    if (!scope.h)
        return stringArray({});
    std::vector<wchar_t> buffer(16384);
    for (DWORD i = 0;; ++i) {
        DWORD length = DWORD(buffer.size()), kind = 0;
        auto status = RegEnumValueW(scope.h, i, buffer.data(), &length, nullptr, &kind, nullptr, nullptr);
        if (status == ERROR_NO_MORE_ITEMS)
            break;
        if (status != ERROR_SUCCESS)
            return stringArray({});
        if (kind != REG_SZ && kind != REG_EXPAND_SZ)
            continue;
        const auto key = QString::fromWCharArray(buffer.data(), int(length));
        if (valid(key))
            values.append(key + '=' + entry(scope.h, key));
    }
    *success = true;
#endif
    return stringArray(values);
}
} // extern "C"
