#pragma once
#include <QtCore>
#ifdef ECC_WINSQLITE
#include <winsqlite3.h>
#else
#include <sqlite3.h>
#endif
#include <memory>

namespace e::rt::sqlite_value {
inline QVariant column(sqlite3_stmt *stmt, int i) {
    switch (sqlite3_column_type(stmt, i)) {
        case SQLITE_INTEGER:
            return qlonglong(sqlite3_column_int64(stmt, i));
        case SQLITE_FLOAT:
            return sqlite3_column_double(stmt, i);
        case SQLITE_BLOB: {
            auto data = static_cast<const char *>(sqlite3_column_blob(stmt, i));
            return QByteArray(data, sqlite3_column_bytes(stmt, i));
        }
        case SQLITE_TEXT: {
            auto data = reinterpret_cast<const char *>(sqlite3_column_text(stmt, i));
            return QString::fromUtf8(data, sqlite3_column_bytes(stmt, i));
        }
        default:
            return {}; // SQL NULL
    }
}

inline int bind(sqlite3_stmt *stmt, int index, const QVariant &value) {
    if (!value.isValid())
        return sqlite3_bind_null(stmt, index);
    switch (value.userType()) {
        case QMetaType::QByteArray: {
            auto bytes = value.toByteArray();
            // The C API treats a null buffer as SQL NULL even with length zero.
            if (bytes.isEmpty())
                return sqlite3_bind_zeroblob(stmt, index, 0);
            return sqlite3_bind_blob(stmt, index, bytes.constData(), bytes.size(), SQLITE_TRANSIENT);
        }
        case QMetaType::QDateTime:
        case QMetaType::QString: {
            auto bytes =
                (value.type() == QVariant::DateTime ? value.toDateTime().toString("yyyy-MM-dd HH:mm:ss")
                                                    : value.toString())
                    .toUtf8();
            return sqlite3_bind_text(stmt, index, bytes.isEmpty() ? "" : bytes.constData(), bytes.size(),
                                     SQLITE_TRANSIENT);
        }
        case QMetaType::Double:
        case QMetaType::Float:
            return sqlite3_bind_double(stmt, index, value.toDouble());
        default:
            return sqlite3_bind_int64(stmt, index, value.toLongLong());
    }
}

using Statement = std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)>;
} // namespace e::rt::sqlite_value
