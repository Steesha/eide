#include "filecontrols.hpp"
#include "dates.hpp"
#include "../rt.hpp"
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

namespace e::rt {
namespace {
QString norm(QString input) {
    input.replace('\\', '/');
#ifdef Q_OS_WIN
    if (input.size() == 1 && input[0].isLetter())
        input += ":/";
    else if (input.size() == 2 && input[1] == ':')
        input += '/';
#endif
    if (input.isEmpty())
        input = QDir::currentPath();
    return QDir::cleanPath(QFileInfo(input).absoluteFilePath());
}
QString native(const QString &path) {
    return QDir::toNativeSeparators(path);
}
struct Settings {
    QJsonObject c;
    QStringList numbers, flags, strings;
    QStringList onByDefault;
    EventHandler changed = nullptr;
    explicit Settings(const QJsonObject &data) : c(data) {}
    virtual ~Settings() = default;
    void notify() {
        if (changed)
            changed(nullptr);
    }
    QString str(const QString &key) const { return c[key].toString(); }
    bool yes(const QString &key) const { return c[key].toBool(onByDefault.contains(key)); }
    int number(const QString &key) const { return c[key].toInt(); }
    virtual std::optional<QString> read(const QString &key) const {
        if (flags.contains(key))
            return yes(key) ? "真" : "假";
        if (numbers.contains(key))
            return QString::number(number(key));
        if (strings.contains(key))
            return str(key);
        return {};
    }
    virtual bool write(const QString &key, const QString &value) {
        if (flags.contains(key))
            c[key] = value == "真" || value.toInt() != 0;
        else if (numbers.contains(key))
            c[key] = value.toInt();
        else if (strings.contains(key))
            c[key] = value;
        else
            return false;
        return true;
    }
};
QStringList fileFilters(const QString &filter) {
    QStringList result;
    auto words = filter.split('|');
    for (int i = 0; i + 1 < words.size(); i += 2) {
        QString name = words[i];
        auto patterns = words[i + 1].split(';', Qt::SkipEmptyParts);
        if (patterns.isEmpty())
            continue;
        for (auto &p : patterns)
            if (p == "*.*")
                p = "*";
        name.remove(QRegularExpression(R"(\s*[(（][^()（）]*[*?][^()（）]*[)）]\s*$)"));
        result << name + " (" + patterns.join(' ') + ")";
    }
    if (result.isEmpty())
        result << "所有文件 (*)";
    return result;
}
class Common final : public QWidget, public Settings {
    bool chooseFont(const QStringList &args) {
        QFont f = font();
        if (!str("字体名称").isEmpty())
            f.setFamily(str("字体名称"));
        if (number("字体大小") > 0)
            f.setPointSize(number("字体大小"));
        f.setBold(yes("加粗"));
        f.setItalic(yes("倾斜"));
        f.setStrikeOut(yes("删除线"));
        f.setUnderline(yes("下划线"));
        if (args.contains("--ecc-test")) {
            auto value = args.filter(QRegularExpression("^--font=")).value(0).mid(7);
            if (value.isEmpty())
                return false;
            f.setFamily(value.section(',', 0, 0));
            if (value.section(',', 1, 1).toInt() > 0)
                f.setPointSize(value.section(',', 1, 1).toInt());
        } else {
            bool accepted = false;
            f = QFontDialog::getFont(&accepted, f, window(), "字体");
            if (!accepted)
                return false;
        }
        c["字体名称"] = f.family();
        c["字体大小"] = f.pointSize();
        c["加粗"] = f.bold();
        c["倾斜"] = f.italic();
        c["下划线"] = f.underline();
        c["删除线"] = f.strikeOut();
        return true;
    }

public:
    Common(const QJsonObject &data, QWidget *parent) : QWidget(parent), Settings(data) {
        strings =
            QStringList{"标题", "文件名", "过滤器", "初始目录", "默认文件后缀", "字体名称", "帮助文件名"};
        numbers = QStringList{"类型值", "初始过滤器", "字体颜色", "字体大小", "帮助命令", "帮助标志值"};
        flags = QStringList{"创建时提示", "文件必须存在", "文件覆盖提示", "目录必须存在", "不改变目录",
                            "加粗",       "倾斜",         "删除线",       "下划线"};
        onByDefault = QStringList{"文件必须存在", "文件覆盖提示", "目录必须存在"};
    }
    bool open(const QStringList &args) {
        int kind = number("类型值");
        if (kind == 2)
            return chooseFont(args);
        if (kind == 3) {
            auto path = str("帮助文件名");
            if (args.contains("--ecc-test") || path.isEmpty())
                return false;
            auto ext = QFileInfo(path).suffix().toLower();
            if (!QStringList{"hlp", "chm", "htm", "html", "pdf", "txt"}.contains(ext))
                return false;
            return QDesktopServices::openUrl(QUrl::fromLocalFile(norm(path)));
        }
        if (kind != 0 && kind != 1)
            return false;
        bool save = kind == 1, testing = args.contains("--ecc-test");
        auto file = str("文件名");
        auto options = fileFilters(str("过滤器"));
        int filter = qBound(0, number("初始过滤器"), options.size() - 1);
        auto suffix = str("默认文件后缀");
        if (suffix.startsWith('.'))
            suffix.remove(0, 1);
        if (testing) {
            file = args.filter(QRegularExpression("^--file=")).value(0).mid(7);
            if (file.isEmpty())
                return false;
        } else {
            QFileDialog dialog(window(), str("标题"), norm(str("初始目录")));
            dialog.setAcceptMode(save ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
            dialog.setFileMode(save || !yes("文件必须存在") ? QFileDialog::AnyFile
                                                            : QFileDialog::ExistingFile);
            dialog.setOption(QFileDialog::DontConfirmOverwrite, !yes("文件覆盖提示"));
            dialog.setNameFilters(options);
            dialog.selectNameFilter(options.at(filter));
            if (!file.isEmpty())
                dialog.selectFile(file);
            dialog.setDefaultSuffix(suffix);
            if (!dialog.exec())
                return false;
            file = dialog.selectedFiles().value(0);
            if (file.isEmpty())
                return false;
            filter = qMax(0, options.indexOf(dialog.selectedNameFilter()));
        }
        if (QFileInfo(file).suffix().isEmpty() && !suffix.isEmpty() && !file.endsWith('.'))
            file += "." + suffix;
        QFileInfo info(norm(file));
        if (info.isDir() || (yes("目录必须存在") && !info.dir().exists()))
            return false;
        if (!save && !info.exists()) {
            if (yes("文件必须存在"))
                return false;
            if (yes("创建时提示") && !testing &&
                QMessageBox::question(window(), "打开文件", "文件不存在，是否创建？",
                                      QMessageBox::Yes | QMessageBox::No) != QMessageBox::Yes)
                return false;
        }
        c["文件名"] = native(info.absoluteFilePath());
        c["初始过滤器"] = filter;
        if (!testing && !yes("不改变目录"))
            QDir::setCurrent(info.absolutePath());
        return true;
    }
};
class Drives final : public QComboBox, public Settings {
    void fill(const QString &initial) {
        QSignalBlocker blocked(this);
        clear();
        QFileIconProvider icons;
        auto current = norm(QDir::currentPath());
        QString longest;
        int best = -1;
        QList<QStorageInfo> all = QStorageInfo::mountedVolumes();
        if (all.isEmpty())
            all << QStorageInfo::root();
        for (auto &device : all) {
            auto path = device.rootPath(), id = path;
            if (path.isEmpty() || !device.isValid())
                continue;
            int type = 2;
#ifdef Q_OS_WIN
            type = int(GetDriveTypeW(reinterpret_cast<LPCWSTR>(native(path).utf16())));
            type = type == DRIVE_REMOVABLE ? 1
                   : type == DRIVE_CDROM   ? 3
                   : type == DRIVE_REMOTE  ? 4
                   : type == DRIVE_RAMDISK ? 5
                                           : 2;
            id = path.left(1).toUpper();
#else
            auto fs = device.fileSystemType().toLower();
            if (fs == "tmpfs" || fs == "ramfs")
                type = 5;
            else if (fs == "nfs" || fs == "cifs" || fs == "smbfs")
                type = 4;
            else if (fs == "iso9660" || fs == "udf")
                type = 3;
            else if (path.startsWith("/media/") || path.startsWith("/Volumes/"))
                type = 1;
#endif
            if (number("类型值") && type != number("类型值"))
                continue;
            auto label = device.name();
            auto title = native(path) + (label.isEmpty() ? "" : "  " + label);
            addItem(icons.icon(QFileIconProvider::Drive), title, id);
            if ((current == path || current.startsWith(path.endsWith('/') ? path : path + "/")) &&
                path.size() > longest.size()) {
                longest = path;
                best = count() - 1;
            }
        }
        int wanted = findData(initial);
        if (wanted >= 0 || best >= 0)
            setCurrentIndex(wanted < 0 ? best : wanted);
    }

public:
    Drives(const QJsonObject &data, QWidget *parent) : QComboBox(parent), Settings(data) {
        numbers = QStringList{"类型值", "文本颜色", "背景颜色"};
        fill(str("驱动器"));
        connect(this, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { notify(); });
    }
    std::optional<QString> read(const QString &key) const override {
        if (key == "驱动器")
            return currentData().toString();
        return Settings::read(key);
    }
    bool write(const QString &key, const QString &value) override {
        if (key == "驱动器") {
            auto i = findData(value);
            if (i < 0)
                i = findData(value.left(1).toUpper());
            if (i >= 0)
                setCurrentIndex(i);
            return true;
        }
        if (!Settings::write(key, value))
            return false;
        if (key == "类型值")
            fill(currentData().toString());
        return true;
    }
};
class Folders final : public QListWidget, public Settings {
    QString directory;
    void cd(QString path) {
        path = norm(path);
        if (!QFileInfo(path).isDir())
            return;
        bool changed = path != directory;
        directory = path;
        clear();
        QDir dir(path);
        QStringList parents{path};
        while (dir.cdUp() && dir.absolutePath() != parents.first() && parents.size() < 256)
            parents.prepend(dir.absolutePath());
        for (int i = 0; i < parents.size(); ++i) {
            auto text = QFileInfo(parents[i]).fileName();
            auto item = new QListWidgetItem(
                style()->standardIcon(QStyle::SP_DirOpenIcon),
                QString(i * 2, ' ') + (text.isEmpty() ? native(parents[i]) : text), this);
            item->setData(Qt::UserRole, parents[i]);
        }
        setCurrentRow(parents.size() - 1);
        for (auto name :
             QDir(path).entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::IgnoreCase)) {
            auto item = new QListWidgetItem(style()->standardIcon(QStyle::SP_DirClosedIcon),
                                            QString(2 * parents.size(), ' ') + name, this);
            item->setData(Qt::UserRole, QDir(path).absoluteFilePath(name));
        }
        if (changed)
            notify();
    }

public:
    Folders(const QJsonObject &data, QWidget *parent) : QListWidget(parent), Settings(data) {
        numbers = QStringList{"边框", "背景颜色"};
        cd(str("目录"));
        if (directory.isEmpty())
            cd(QDir::currentPath());
        connect(this, &QListWidget::itemActivated, this,
                [this](auto item) { cd(item->data(Qt::UserRole).toString()); });
    }
    std::optional<QString> read(const QString &key) const override {
        if (key == "目录")
            return native(directory);
        return Settings::read(key);
    }
    bool write(const QString &key, const QString &value) override {
        if (key == "目录") {
            cd(value);
            return true;
        }
        return Settings::write(key, value);
    }
};
class Files final : public QListWidget, public Settings {
    QString directory;
    QString selection() const {
        QStringList names;
        for (int i = 0; i < count(); ++i)
            if (item(i)->isSelected())
                names << item(i)->text();
        return names.join(';');
    }
    bool include(const QFileInfo &file) const {
        bool hidden = file.isHidden(), readonly = !file.isWritable(), system = false, archive = false;
#ifdef Q_OS_WIN
        auto attrs = GetFileAttributesW(reinterpret_cast<LPCWSTR>(native(file.absoluteFilePath()).utf16()));
        if (attrs != INVALID_FILE_ATTRIBUTES) {
            hidden = attrs & FILE_ATTRIBUTE_HIDDEN;
            readonly = attrs & FILE_ATTRIBUTE_READONLY;
            system = attrs & FILE_ATTRIBUTE_SYSTEM;
            archive = attrs & FILE_ATTRIBUTE_ARCHIVE;
        }
#endif
        if ((hidden && !yes("隐藏")) || (readonly && !yes("只读")) || (system && !yes("系统")) ||
            (archive && !yes("存档")) || (!hidden && !readonly && !system && !archive && !yes("通常")))
            return false;
        auto date = file.lastModified().date();
        for (auto key : {"最小日期", "最大日期"}) {
            double n = c[key].toDouble();
            if (n && (QString(key) == "最小日期" ? date < civil(n).date() : date > civil(n).date()))
                return false;
        }
        return true;
    }
    void refresh() {
        auto old = selection();
        {
            QSignalBlocker guard(this);
            clear();
            setSelectionMode(yes("允许选择多项") ? ExtendedSelection : SingleSelection);
            auto patterns = str("通配符").split(';', Qt::SkipEmptyParts);
            if (patterns.isEmpty())
                patterns << "*";
            for (auto &p : patterns)
                if (p == "*.*")
                    p = "*";
            auto entries = QDir(directory).entryInfoList(
                patterns, QDir::Files | QDir::Hidden | QDir::System, QDir::Name | QDir::IgnoreCase);
            for (auto &file : entries)
                if (file.isFile() && include(file))
                    addItem(file.fileName());
        }
        if (!old.isEmpty())
            notify();
    }

public:
    EventHandler activated = nullptr;
    Files(const QJsonObject &data, QWidget *parent) : QListWidget(parent), Settings(data) {
        flags = QStringList{"通常", "存档", "只读", "系统", "隐藏", "允许选择多项"};
        strings = QStringList{"通配符"};
        numbers = QStringList{"边框", "文本颜色", "背景颜色"};
        onByDefault = QStringList{"通常", "存档", "只读"};
        directory = norm(str("目录"));
        refresh();
        connect(this, &QListWidget::itemSelectionChanged, this, [this] { notify(); });
        connect(this, &QListWidget::itemActivated, this, [this] {
            if (activated)
                activated(nullptr);
        });
        if (!str("被选择文件").isEmpty())
            write("被选择文件", str("被选择文件"));
    }
    std::optional<QString> read(const QString &key) const override {
        if (key == "目录")
            return native(directory);
        if (key == "被选择文件")
            return selection();
        if (key == "最小日期" || key == "最大日期")
            return dateText(civil(c[key].toDouble()));
        return Settings::read(key);
    }
    bool write(const QString &key, const QString &value) override {
        if (key == "被选择文件") {
            auto old = selection();
            {
                QSignalBlocker guard(this);
                auto names = value.split(';', Qt::SkipEmptyParts);
                clearSelection();
                for (int i = 0; i < count(); ++i)
                    if (names.contains(item(i)->text(), Qt::CaseInsensitive)) {
                        item(i)->setSelected(true);
                        if (!yes("允许选择多项"))
                            break;
                    }
            }
            if (selection() != old)
                notify();
            return true;
        }
        if (key == "目录") {
            directory = norm(value);
        } else if (key == "最小日期" || key == "最大日期") {
            auto date = parseDate(value);
            c[key] = date.isValid() ? serial(date.date()) : 0.;
        } else if (!Settings::write(key, value))
            return false;
        refresh();
        return true;
    }
};
} // namespace
QStringList chooseFiles(QWidget *parent, const QString &title, const QString &filter, int selected,
                        const QString &directory, bool keepDirectory, const QStringList &args) {
    const bool testing = args.contains("--ecc-test");
    const auto before = QDir::currentPath();
    QStringList files;
    if (testing) {
        for (const auto &arg : args)
            if (arg.startsWith("--file="))
                files << arg.mid(7);
    } else {
        const auto options = fileFilters(filter);
        QFileDialog dialog(parent, title, norm(directory));
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        dialog.setFileMode(QFileDialog::ExistingFiles);
        dialog.setNameFilters(options);
        dialog.selectNameFilter(options.at(qBound(0, selected, options.size() - 1)));
        if (dialog.exec() == QDialog::Accepted)
            files = dialog.selectedFiles();
        if (QDir::currentPath() != before)
            QDir::setCurrent(before);
    }
    for (auto &file : files) {
        QFileInfo info(norm(file));
        if (file.isEmpty() || !info.isFile())
            return {};
        file = native(info.absoluteFilePath());
    }
    if (!files.isEmpty() && !keepDirectory && !testing)
        QDir::setCurrent(QFileInfo(files.first()).absolutePath());
    return files;
}
QWidget *makeFileControl(const QString &kind, const QJsonObject &c, QWidget *parent) {
    if (kind == "通用对话框")
        return new Common(c, parent);
    if (kind == "驱动器框")
        return new Drives(c, parent);
    if (kind == "目录框")
        return new Folders(c, parent);
    if (kind == "文件框")
        return new Files(c, parent);
    return nullptr;
}
bool bindFileControl(QObject *obj, const QString &event, EventHandler handler) {
    auto view = dynamic_cast<Settings *>(obj);
    if (!view)
        return false;
    if (event == "驱动器被改变" || event == "目录被改变" || event == "选择文件被改变") {
        view->changed = handler;
        return true;
    }
    if (auto f = dynamic_cast<Files *>(obj); f && event == "双击选择") {
        f->activated = handler;
        return true;
    }
    return false;
}
std::optional<QString> readFileControl(QObject *obj, const QString &key) {
    auto view = dynamic_cast<Settings *>(obj);
    return view ? view->read(key == "类型" ? "类型值" : key) : std::nullopt;
}
bool writeFileControl(QObject *obj, const QString &key, const QString &value) {
    auto view = dynamic_cast<Settings *>(obj);
    return view && view->write(key == "类型" ? "类型值" : key, value);
}
bool openDialog(QObject *obj, const QStringList &args) {
    auto dialog = dynamic_cast<Common *>(obj);
    if (!dialog)
        error("该命令需要通用对话框");
    return dialog->open(args);
}
} // namespace e::rt
