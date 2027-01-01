#include "../rt_array.hpp"
#include <QApplication>
#include <QDesktopServices>
#include <QFileDialog>
#include <QMessageBox>
#include <QProgressDialog>
#include <memory>
#include <vector>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#endif

using namespace e::rt;
extern "C" i32 e_desktop_ui();

namespace {
QString path(const Object *value) {
    return str(value).replace('\\', '/');
}
QStringList expandSources(const Array *sources) {
    QStringList result;
    if (!sources)
        return {};
    for (const auto &item : sources->data) {
        auto s = path(item.object);
        if (s.isEmpty() || s.contains(QChar::Null))
            return {};
        QFileInfo info(s);
        auto name = info.fileName();
        if (name.isEmpty() || name == "." || name == "..")
            return {};
        if (name.contains('*') || name.contains('?')) {
            auto dir = info.dir();
            auto found = dir.entryInfoList({name}, QDir::AllEntries | QDir::NoDotAndDotDot, QDir::Name);
            if (found.isEmpty())
                return {};
            for (auto &item : found)
                result << item.absoluteFilePath();
        } else if (info.exists() || info.isSymLink())
            result << info.absoluteFilePath();
        else
            return {};
    }
    result.removeDuplicates();
    return result;
}
bool copyItem(const QFileInfo &from, const QString &to, QProgressDialog *progress, int depth = 0) {
    if (depth > 128 || QFileInfo::exists(to) || QFileInfo(to).isSymLink())
        return false;
    if (progress) {
        progress->setLabelText(QDir::toNativeSeparators(from.absoluteFilePath()));
        QApplication::processEvents();
        if (progress->wasCanceled())
            return false;
    }
    if (from.isSymLink())
        return QFile::link(from.symLinkTarget(), to);
    if (from.isFile())
        return QFile::copy(from.absoluteFilePath(), to);
    if (!from.isDir() || !from.isReadable() || !QDir().mkdir(to))
        return false;
    QDir dir(from.absoluteFilePath());
    for (const auto &child : dir.entryInfoList(QDir::AllEntries | QDir::Hidden | QDir::NoDotAndDotDot)) {
        if (!copyItem(child, QDir(to).filePath(child.fileName()), progress, depth + 1))
            return false;
    }
    return true;
}
enum class Action { Copy, Move, Trash };
i32 transfer(Action action, Object *destination, const Array *sources, i32 flags) {
    auto files = expandSources(sources);
    if (files.isEmpty())
        return 0;
    QDir folder(path(destination));
    bool trash = action == Action::Trash;
    if (!trash && (path(destination).isEmpty() || !folder.exists()))
        return 0;
    bool withUi = e_desktop_ui();
    if (trash && !withUi)
        return 0;
    if (trash && !(flags & 1) &&
        QMessageBox::question(nullptr, "删除到回收站",
                              QString("将选中的 %1 项移到回收站？").arg(files.size()),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return 0;
    std::unique_ptr<QProgressDialog> progress;
    if (withUi && !(flags & 4)) {
        progress = std::make_unique<QProgressDialog>(QString{}, "取消", 0, files.size());
        progress->setWindowTitle(trash ? "删除到回收站" : action == Action::Copy ? "复制文件" : "移动文件");
        progress->setWindowModality(Qt::ApplicationModal);
        progress->setMinimumDuration(250);
    }
    int index = 0;
    for (const auto &src : files) {
        QFileInfo info(src);
        if (progress) {
            progress->setLabelText(QDir::toNativeSeparators(src));
            progress->setValue(index++);
            if (progress->wasCanceled())
                return 0;
        }
        auto dest = folder.absoluteFilePath(info.fileName());
        if (!trash) {
            if (QFileInfo::exists(dest) || QFileInfo(dest).isSymLink())
                return 0;
            if (info.isDir() && !info.isSymLink()) {
                auto source = info.canonicalFilePath(), target = folder.canonicalPath();
                if (source.isEmpty() || target.isEmpty())
                    return 0;
                auto relative = QDir(source).relativeFilePath(target);
                if (!QDir::isAbsolutePath(relative) && relative != ".." && !relative.startsWith("../"))
                    return 0;
            }
        }
        bool ok = false;
        if (trash)
            ok = QFile::moveToTrash(src);
        else if (action == Action::Copy)
            ok = copyItem(info, dest, progress.get());
        else if (info.isDir() && !info.isSymLink())
            ok = QDir().rename(src, dest);
        else
            ok = QFile::rename(src, dest);
        if (!ok) {
            if (trash && !(flags & 2))
                QMessageBox::warning(nullptr, "删除到回收站", "无法移到回收站\n" + src);
            return 0;
        }
    }
    if (progress)
        progress->setValue(files.size());
    return 1;
}
#ifdef Q_OS_WIN
const wchar_t *wide(const QString &s) {
    return reinterpret_cast<const wchar_t *>(s.utf16());
}
QString shortcutPath(Object *name) {
    auto s = path(name);
    if (s.isEmpty())
        return {};
    if (QFileInfo(s).suffix().isEmpty())
        s += ".lnk";
    return QDir::toNativeSeparators(QFileInfo(s).absoluteFilePath());
}
struct ShortcutFile {
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IShellLinkW *link = nullptr;
    IPersistFile *file = nullptr;
    ShortcutFile() {
        if (FAILED(status) && status != RPC_E_CHANGED_MODE)
            return;
        if (SUCCEEDED(
                CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))))
            link->QueryInterface(IID_PPV_ARGS(&file));
    }
    ~ShortcutFile() {
        if (file)
            file->Release();
        if (link)
            link->Release();
        if (SUCCEEDED(status))
            CoUninitialize();
    }
};
#endif
} // namespace

extern "C" {
#ifdef Q_OS_WIN
i32 e_shortcut_create(Object *name, Object *target, Object *description, Object *parameters,
                      Object *folder) {
    auto file = shortcutPath(name);
    if (file.isEmpty() || path(target).isEmpty())
        return 0;
    ShortcutFile obj;
    if (!obj.file || FAILED(obj.link->SetPath(wide(QDir::toNativeSeparators(path(target))))))
        return 0;
    if (description && FAILED(obj.link->SetDescription(wide(str(description)))))
        return 0;
    if (parameters && FAILED(obj.link->SetArguments(wide(str(parameters)))))
        return 0;
    if (folder && FAILED(obj.link->SetWorkingDirectory(wide(QDir::toNativeSeparators(path(folder))))))
        return 0;
    return SUCCEEDED(obj.file->Save(wide(file), TRUE));
}
Object *e_shortcut_target(Object *name) {
    auto file = shortcutPath(name);
    ShortcutFile obj;
    if (file.isEmpty() || !obj.file || FAILED(obj.file->Load(wide(file), STGM_READ)))
        return text("");
    wchar_t value[32768]{};
    if (FAILED(obj.link->GetPath(value, 32768, nullptr, SLGP_RAWPATH)))
        return text("");
    return text(QString::fromWCharArray(value));
}
Object *e_shortcut_details(Object *name, Object **arguments, Object **icon, Object **folder, i32 *hotkey,
                           i32 *show, Object **description, Object **details) {
    const auto file = shortcutPath(name);
    ShortcutFile obj;
    if (file.isEmpty() || !obj.file || FAILED(obj.file->Load(wide(file), STGM_READ)))
        return text("");
    constexpr int capacity = 32768;
    std::vector<wchar_t> buffer(capacity);
    WIN32_FIND_DATAW data{};
    if (FAILED(obj.link->GetPath(buffer.data(), capacity, &data, 0)))
        return text("");
    const auto target = QString::fromWCharArray(buffer.data());
    auto get = [&](Object **out, auto method) {
        buffer[0] = 0;
        replace(out, SUCCEEDED((obj.link->*method)(buffer.data(), capacity))
                         ? QString::fromWCharArray(buffer.data())
                         : QString());
    };
    get(arguments, &IShellLinkW::GetArguments);
    get(folder, &IShellLinkW::GetWorkingDirectory);
    get(description, &IShellLinkW::GetDescription);
    int index = 0, mode = 0;
    buffer[0] = 0;
    replace(icon, SUCCEEDED(obj.link->GetIconLocation(buffer.data(), capacity, &index))
                      ? QString::fromWCharArray(buffer.data())
                      : QString());
    WORD key = 0;
    *hotkey = SUCCEEDED(obj.link->GetHotkey(&key)) ? key : 0;
    *show = SUCCEEDED(obj.link->GetShowCmd(&mode)) ? mode : 0;
    static_assert(sizeof(data) == 592, "WIN32_FIND_DATAW size");
    auto result = new Text(QByteArray(reinterpret_cast<const char *>(&data), sizeof(data)));
    release(*details);
    *details = result;
    return text(target);
}
#endif
Object *e_browse_folder(Object *title, i32 includeFiles) {
    if (!e_desktop_ui())
        return text("");
    QFileDialog dialog(nullptr, str(title));
    dialog.setFileMode(QFileDialog::Directory);
    dialog.setOption(QFileDialog::ShowDirsOnly, !includeFiles);
    if (dialog.exec() != QDialog::Accepted)
        return text("");
    return text(QDir::toNativeSeparators(dialog.selectedFiles().value(0)));
}
i32 e_recycle(i32 flags, const Array *files) {
    return transfer(Action::Trash, nullptr, files, flags);
}
i32 e_desktop_transfer(Object *dest, const Array *files, i32 move) {
    return transfer(move ? Action::Move : Action::Copy, dest, files, 0);
}
void e_desktop_open(i32 command, Object *target, Object *parameters, Object *cwd, i32 display) {
    auto name = path(target);
    if (name.isEmpty() || !e_desktop_ui() || command < 0 || command > 5)
        return;
    auto url = QUrl(name);
    bool web = url.scheme() == "http" || url.scheme() == "https" || url.scheme() == "mailto";
#ifdef Q_OS_WIN
    const wchar_t *verbs[]{L"open", L"edit", L"explore", L"find", L"open", L"print"};
    const int show[]{SW_SHOWNORMAL,    SW_HIDE,           SW_SHOWNORMAL,     SW_SHOWMINIMIZED,
                     SW_SHOWMAXIMIZED, SW_SHOWNOACTIVATE, SW_SHOWMINNOACTIVE};
    auto directory = QDir::toNativeSeparators(path(cwd)), args = str(parameters);
    if (!web)
        name = QDir::toNativeSeparators(name);
    ShellExecuteW(nullptr, verbs[command], wide(name), args.isEmpty() ? nullptr : wide(args),
                  directory.isEmpty() ? nullptr : wide(directory),
                  show[display >= 1 && display <= 6 ? display : 0]);
#else
    if (command == 3 || command == 5 || !str(parameters).isEmpty() || display)
        error("执行的命令行、显示方式、寻找或打印选项需要 Windows");
    if (!web) {
        auto file = QDir(path(cwd)).absoluteFilePath(name);
        url = QUrl::fromLocalFile(file);
    }
    QDesktopServices::openUrl(url);
#endif
}
Object *e_desktop_path(i32 type) {
    QString dir;
    if (type == 11)
        dir = QDir::tempPath();
#ifdef Q_OS_WIN
    if (type >= 1 && type <= 10) {
        static const int ids[]{CSIDL_PERSONAL,  CSIDL_FAVORITES, CSIDL_DESKTOPDIRECTORY, CSIDL_FONTS,
                               CSIDL_STARTMENU, CSIDL_PROGRAMS,  CSIDL_STARTUP,          CSIDL_APPDATA,
                               CSIDL_WINDOWS,   CSIDL_SYSTEM};
        wchar_t location[MAX_PATH]{};
        if (SUCCEEDED(SHGetFolderPathW(nullptr, ids[type - 1], nullptr, SHGFP_TYPE_CURRENT, location)))
            dir = QString::fromWCharArray(location);
    }
#else
    switch (type) {
        case 1:
            dir = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
            break;
        case 3:
            dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
            break;
        case 4:
            dir = QStandardPaths::writableLocation(QStandardPaths::FontsLocation);
            break;
        case 8:
            dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
            break;
    }
#endif
    if (dir.isEmpty())
        return text("");
    dir = QDir::cleanPath(QDir::fromNativeSeparators(dir));
    if (!dir.endsWith('/'))
        dir += '/';
    return text(QDir::toNativeSeparators(dir));
}
}
