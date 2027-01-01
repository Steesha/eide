#include "variant.hpp"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

using namespace e::rt;
extern "C" i32 e_testing();
namespace {
enum class Action { Read, Write, Remove };
struct Name {
    QString app, section, key;
    bool defaultValue = false;
    Name(Object *a, Object *s, Object *k) : app(str(a)), section(str(s)), key(str(k)) {}
    Name(i32 root, Object *path) {
        if (root != 3 || bytes(path).contains('\0'))
            return; // #现行用户
        const auto parts = str(path).split('\\');
        if (parts.size() != 4 || parts[0].compare("Software", Qt::CaseInsensitive) || parts[1].isEmpty() ||
            parts[2].isEmpty())
            return;
        app = parts[1];
        section = parts[2];
        key = parts[3];
        // In the full path form, a trailing separator denotes a default
        // value. Removing it must never remove the containing section.
        defaultValue = key.isEmpty();
    }
    bool isGroup() const { return key.isEmpty() && !defaultValue; }
    bool valid(Action op) const {
        // These commands address an application's settings, never a hive,
        // an absolute path, or an arbitrary tree of subkeys.
        if (app.isEmpty() || (section.isEmpty() && !key.isEmpty()))
            return false;
        if (op != Action::Remove && (section.isEmpty() || isGroup()))
            return false;
        for (const auto *part : {&app, &section, &key})
            if (part->contains(QChar::Null) || part->contains('/') || part->contains('\\') ||
                *part == "." || *part == "..")
                return false;
        return true;
    }
};
QVariant inMemory(const Name &name, Action op, const QVariant &value) {
    using Section = QMap<QString, QVariant>;
    static QMap<QString, QMap<QString, Section>> settings;
    auto app = name.app.toCaseFolded(), section = name.section.toCaseFolded(),
         key = name.key.toCaseFolded();
    if (op == Action::Write) {
        settings[app][section][key] = value;
        return true;
    }
    if (op == Action::Read)
        return settings.value(app).value(section).value(key);
    if (!settings.contains(app))
        return false;
    auto &groups = settings[app];
    if (section.isEmpty())
        return groups.isEmpty() && settings.remove(app);
    if (name.isGroup())
        return groups.remove(section) != 0;
    return groups.contains(section) && groups[section].remove(key) != 0;
}
#ifdef Q_OS_WIN
const wchar_t *wide(const QString &name) {
    return reinterpret_cast<const wchar_t *>(name.utf16());
}
struct Key {
    HKEY h = nullptr;
    ~Key() {
        if (h)
            RegCloseKey(h);
    }
};
QVariant native(const Name &name, Action op, const QVariant &value) {
    QString path = "Software\\" + name.app;
    if (!name.section.isEmpty())
        path += "\\" + name.section;
    if (op == Action::Remove && name.isGroup()) {
        // RegDeleteKey cannot remove a key with subkeys.
        return RegDeleteKeyW(HKEY_CURRENT_USER, wide(path)) == ERROR_SUCCESS;
    }
    Key key;
    if (op == Action::Write) {
        if (RegCreateKeyExW(HKEY_CURRENT_USER, wide(path), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key.h,
                            nullptr) != ERROR_SUCCESS)
            return false;
        auto put = [&](DWORD type, const void *data, DWORD size) {
            return RegSetValueExW(key.h, wide(name.key), 0, type, static_cast<const BYTE *>(data), size) ==
                   ERROR_SUCCESS;
        };
        if (value.type() == QVariant::Int) {
            DWORD number = DWORD(value.toInt());
            return put(REG_DWORD, &number, sizeof(number));
        }
        if (value.type() == QVariant::ByteArray) {
            auto data = value.toByteArray();
            return put(REG_BINARY, data.constData(), DWORD(data.size()));
        }
        auto s = value.toString();
        return put(REG_SZ, s.utf16(), DWORD(s.size() + 1) * sizeof(wchar_t));
    }
    if (RegOpenKeyExW(HKEY_CURRENT_USER, wide(path), 0,
                      op == Action::Read ? KEY_QUERY_VALUE : KEY_SET_VALUE, &key.h) != ERROR_SUCCESS)
        return {};
    if (op == Action::Remove)
        return RegDeleteValueW(key.h, wide(name.key)) == ERROR_SUCCESS;
    DWORD type = 0, size = 0;
    auto query = [&](void *data) {
        return RegQueryValueExW(key.h, wide(name.key), nullptr, &type, static_cast<BYTE *>(data), &size) ==
               ERROR_SUCCESS;
    };
    if (!query(nullptr) || size > 64 * 1024 * 1024)
        return {};
    QByteArray data(int(size), 0);
    if (!query(data.data()))
        return {};
    data.resize(int(size));
    if (type == REG_DWORD && size == 4)
        return qFromLittleEndian<qint32>(data.constData());
    if (type == REG_BINARY)
        return data;
    if (type == REG_SZ && !(size % 2)) {
        auto text = QString::fromUtf16(reinterpret_cast<const ushort *>(data.constData()), int(size / 2));
        if (text.endsWith(QChar::Null))
            text.chop(1);
        return text;
    }
    return {};
}
#else
QVariant native(const Name &name, Action op, const QVariant &value) {
    auto encode = [](const QString &s) {
        return QString::fromLatin1(QUrl::toPercentEncoding(s.toCaseFolded()));
    };
    auto root = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (root.isEmpty())
        return {};
    auto path = QDir(root).filePath("ecc/" + encode(name.app) + ".ini");
    QSettings store(path, QSettings::IniFormat);
    auto section = "s-" + encode(name.section), key = section + "/k-" + encode(name.key);
    if (op == Action::Read) {
        // IniFormat cannot otherwise distinguish a number from numeric text
        // after the application exits. Preserve type and all embedded NULs.
        auto data = store.value(key).toByteArray();
        if (data.isEmpty())
            return {};
        switch (data.at(0)) {
            case 'T':
                return QString::fromUtf8(data.mid(1));
            case 'B':
                return data.mid(1);
            case 'I': {
                bool ok = false;
                int n = data.mid(1).toInt(&ok);
                if (ok)
                    return n;
                break;
            }
        }
        return {};
    }
    if (op == Action::Write) {
        QByteArray data;
        if (value.type() == QVariant::Int)
            data = 'I' + QByteArray::number(value.toInt());
        else if (value.type() == QVariant::ByteArray)
            data = 'B' + value.toByteArray();
        else
            data = 'T' + value.toString().toUtf8();
        store.setValue("application", true);
        store.setValue(section + "/section", true);
        store.setValue(key, data);
    } else if (name.section.isEmpty()) {
        if (!store.contains("application") || !store.childGroups().isEmpty())
            return false;
        store.clear();
    } else if (name.isGroup()) {
        if (!store.contains(section + "/section"))
            return false;
        store.remove(section);
    } else {
        if (!store.contains(key))
            return false;
        store.remove(key);
    }
    store.sync();
    return store.status() == QSettings::NoError;
}
#endif
QVariant apply(const Name &name, Action op, const QVariant &value = {}) {
    if (!name.valid(op))
        return {};
    return e_testing() ? inMemory(name, op, value) : native(name, op, value);
}
Object *readData(const Name &name, i32 kind, Object *fallback) {
    auto v = apply(name, Action::Read);
    if (kind == 1 && v.type() == QVariant::String)
        return text(v.toString());
    if (kind == 2 && v.type() == QVariant::ByteArray)
        return new Text(v.toByteArray());
    return new Text(bytes(fallback));
}
i32 readNumber(const Name &name, i32 fallback) {
    auto v = apply(name, Action::Read);
    return v.type() == QVariant::Int ? v.toInt() : fallback;
}
bool writeData(const Name &name, const ComponentValue *data) {
    if (!data)
        return false;
    const auto &v = data->value;
    switch (v.userType()) {
        case QMetaType::QString:
        case QMetaType::QByteArray:
            return apply(name, Action::Write, v).toBool();
        case QMetaType::UChar:
        case QMetaType::Short:
        case QMetaType::Int:
        case QMetaType::LongLong:
        case QMetaType::Float:
        case QMetaType::Double: {
            i32 number = 0;
            return writeValue(&number, e::ir::Int, v) && apply(name, Action::Write, number).toBool();
        }
        default:
            return false;
    }
}
} // namespace

extern "C" Object *e_pref_read(Object *a, Object *s, Object *k, i32 kind, Object *fallback) {
    return readData({a, s, k}, kind, fallback);
}
extern "C" i32 e_pref_number(Object *a, Object *s, Object *k, i32 fallback) {
    return readNumber({a, s, k}, fallback);
}
extern "C" i32 e_pref_write(Object *a, Object *s, Object *k, i32 kind, Object *data, i32 number) {
    if (kind == 4)
        return writeData({a, s, k}, static_cast<ComponentValue *>(data));
    QVariant value = kind == 1 ? QVariant(str(data)) : kind == 2 ? QVariant(bytes(data)) : QVariant(number);
    return apply({a, s, k}, Action::Write, value).toBool();
}
extern "C" i32 e_pref_remove(Object *a, Object *s, Object *k) {
    return apply({a, s, k}, Action::Remove).toBool();
}
extern "C" Object *e_setting_read(i32 root, Object *path, i32 kind, Object *fallback) {
    return readData({root, path}, kind, fallback);
}
extern "C" i32 e_setting_number(i32 root, Object *path, i32 fallback) {
    return readNumber({root, path}, fallback);
}
extern "C" i32 e_setting_write(i32 root, Object *path, const ComponentValue *data) {
    return writeData({root, path}, data);
}
extern "C" i32 e_setting_remove(i32 root, Object *path) {
    return apply({root, path}, Action::Remove).toBool();
}
extern "C" i32 e_setting_exists(i32 root, Object *path) {
    return apply({root, path}, Action::Read).isValid();
}
