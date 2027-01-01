// Runtime calls have a stable C ABI. No Qt types are exposed in generated IR.
#include <QtWidgets>
#include "hierarchy.hpp"
#include "platform/arguments.hpp"
#include "platform/display.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <random>
#include <vector>
#ifdef Q_OS_WIN
#include "platform/localfile_win.hpp"
#include <fcntl.h>
#include <io.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

#include "rt_record.hpp"
#include "libs/dates.hpp"
#include "libs/variant.hpp"
#include "libs/datecontrols.hpp"
#include "libs/extra.hpp"
#include "libs/extensions.hpp"
#include "libs/editbox.hpp"
#include "libs/range.hpp"
#include "libs/lists.hpp"
#include "libs/items.hpp"
#include "libs/window.hpp"
#include "libs/filecontrols.hpp"
#include "libs/pinyin.hpp"
#include "libs/animation.hpp"
#include "libs/fonts.hpp"
#include "libs/images.hpp"
#include "libs/drawing.hpp"
#include "libs/canvas.hpp"
#include "libs/printer.hpp"
#include "libs/picture.hpp"
#include "libs/dispatch.hpp"
#include "libs/media.hpp"
using namespace e::rt;
#ifdef Q_OS_WIN
namespace e::rt {
QFunctionPointer bufferApi(QFunctionPointer api, const char *name);
}
#endif
namespace {
Object *copyObject(Object *o);
Object *copyObject(Object *o) {
    if (auto native = dynamic_cast<NativeObject *>(o))
        return native->clone();
    if (auto blob = dynamic_cast<Text *>(o))
        return new Text(blob->data, blob->original);
    if (auto a = dynamic_cast<Array *>(o)) {
        auto result = new Array(a->managed);
        result->data = a->data;
        result->dims = a->dims;
        result->make = a->make;
        if (result->managed)
            for (auto &s : result->data)
                s.object = copyObject(s.object);
        return result;
    }
    auto r = dynamic_cast<Record *>(o);
    if (!r)
        return retain(o);
    // Preserve the dynamic class when a derived object is copied through
    // a base variable or array. A copy owns its own fields and destructor.
    return new Record(*r, copyObject);
}
// User records and native objects do not have a QVariant representation.
// Preserve the managed value and its exact type, never a caller's stack slot.
struct BoxedObject final : ComponentValue {
    Object *object;
    e::ir::T type;
    i32 typeId;
    BoxedObject(Object *value, i32 tag, i32 id)
        : ComponentValue({}), object(retain(value)), type(e::ir::T(tag)), typeId(id) {}
    ~BoxedObject() override { release(object); }
    e::ir::T kind() const override { return type; }
};
Object *boxedObject(const ComponentValue *value, i32 tag, i32 id) {
    auto box = dynamic_cast<const BoxedObject *>(value);
    if (!box || box->type != e::ir::T(tag) || box->typeId != id)
        error("通用型中的对象类型不匹配");
    return box->object;
}
QColor color(int value) {
    return QColor(value & 255, (value >> 8) & 255, (value >> 16) & 255);
}
int colorValue(QColor c) {
    return c.red() + (c.green() << 8) + (c.blue() << 16);
}
class ColorButton final : public QPushButton {
public:
    explicit ColorButton(QWidget *parent) : QPushButton(parent) {
        QObject::connect(this, &QAbstractButton::clicked, this, [this] {
            auto choice = QColorDialog::getColor(color(value), this);
            if (choice.isValid())
                set(colorValue(choice));
        });
        set(0);
    }
    int value = -1;
    std::function<void()> changed;
    void set(int n) {
        if (n == value)
            return;
        value = n;
        setStyleSheet("background-color: " + color(value).name());
        if (changed)
            changed();
    }
};
struct Interface {
    std::unique_ptr<QApplication> app;
    QMap<QString, Window *> forms;
    QMap<QString, QJsonObject> designs;
    QMap<QString, QString> parentNames;
    struct Design {
        QJsonObject attrs;
        QString parent;
        int page = 0;
        bool temporary = false;
    };
    QMap<QString, Design> controls;
    QMap<QString, QStringList> order, declared;
    QMap<i32, QStringList> searches;
    i32 nextSearch = 0;
    Dispatch dispatch;
    quint64 copies = 0;
    void registerWindow(const QString &window, const QJsonObject &form) {
        designs[window] = form;
        auto entries = form["组件"].toArray();
        e::Hierarchy tree(entries);
        // The creation order is parent first and back to front. A search
        // instead exposes the design file's order, including nested children.
        for (auto item : entries)
            declared[window] << window + "." + item.toObject()["名称"].toString();
        for (int i : tree.order) {
            auto c = entries.at(i).toObject();
            auto node = tree.nodes[i];
            auto name = window + "." + c["名称"].toString();
            auto parent = node.parent >= 0
                              ? window + "." + entries.at(node.parent).toObject()["名称"].toString()
                              : window;
            controls[name] = {c, parent, node.page, false};
            order[window] << name;
        }
    }
    void forget(const QString &name) {
        auto obj = items.take(name);
        if (!obj)
            return;
        events.remove(obj);
        auto temp = controls.value(name).temporary;
        dispatch.forget(name, temp);
        if (temp) {
            controls.remove(name);
            order[name.section('.', 0, 0)].removeAll(name);
            declared[name.section('.', 0, 0)].removeAll(name);
        }
        if (auto timer = qobject_cast<QTimer *>(obj))
            timer->stop();
    }

    QMap<QString, QEventLoop *> loops;
    bool started = false;
    QMap<QString, QObject *> items;
    QString start;
    QStringList options;
    QMap<QObject *, Events *> events;
    void finish() {
        mediaControl(196);
        for (auto filter : events)
            delete filter;
        events.clear();
        if (app)
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        qDeleteAll(forms);
        forms.clear();
        items.clear();
        app.reset();
    }
    QWidget *activeForm() const {
        if (!app || app->thread() != QThread::currentThread())
            return nullptr;
        auto active = QApplication::activeWindow();
        if (active && forms.contains(items.key(active)))
            return active;
        if (auto window = forms.value(start))
            return window;
        return forms.isEmpty() ? nullptr : forms.first();
    }
    QObject *get(const QString &name) {
        auto *object = items.value(name);
        if (!object)
            error("未知组件 " + name);
        return object;
    }
    void retire(const QString &name) {
        auto window = forms.take(name);
        if (!window)
            return;
        for (auto child : parentNames.keys(name))
            if (auto w = forms.value(child))
                w->close();
        parentNames.remove(name);
        for (auto it = searches.begin(); it != searches.end();) {
            if (it.value().value(0).section('.', 0, 0) == name)
                it = searches.erase(it);
            else
                ++it;
        }
        for (auto &key : order.value(name))
            forget(key);
        forget(name);
        if (auto loop = loops.take(name))
            loop->quit();
        window->deleteLater();
    }
    QString read(const QString &name, const QString &key);
    void write(const QString &name, const QString &key, const QString &s);
};
Interface ui;
QStringList arguments;
QFileInfo program;
QString workingRoot;
QElapsedTimer uptime;
QString Interface::read(const QString &name, const QString &key) {
    auto obj = get(name);
    if (auto menu = qobject_cast<QAction *>(obj)) {
        if (key == "标题")
            return menu->text();
        if (key == "选中")
            return menu->isChecked() ? "真" : "假";
        if (key == "禁止")
            return menu->isEnabled() ? "假" : "真";
        if (key == "可视")
            return menu->isVisible() ? "真" : "假";
        error("菜单属性不可读 " + key);
    }
    if (auto animation = readAnimation(obj, key))
        return *animation;
    if (auto file = readFileControl(obj, key))
        return *file;
    if (auto date = readDateControl(obj, key))
        return *date;
    if (auto api = extension(obj))
        if (auto value = api->read(obj, key))
            return *value;
    if (auto extra = readExtraControl(obj, key))
        return *extra;
    if (auto items = readItems(obj, key))
        return *items;
    if (auto value = pictureProperty(obj, key))
        return *value;
    if (auto list = readList(obj, key))
        return *list;
    if (auto c = dynamic_cast<ColorButton *>(obj); c && key == "颜色")
        return QString::number(c->value);
    if (auto c = dynamic_cast<Printer *>(obj))
        if (auto value = c->read(key))
            return *value;
    if (auto c = dynamic_cast<Canvas *>(obj))
        if (auto value = c->read(key))
            return *value;
    if (auto tabs = qobject_cast<QTabWidget *>(obj); tabs && key == "现行子夹")
        return QString::number(tabs->currentIndex());
    if (auto t = qobject_cast<QTimer *>(obj)) {
        if (key == "标记")
            return t->property("tag").toString();
        if (key == "时钟周期")
            return QString::number(t->isActive() ? t->interval() : 0);
        error("时钟不支持属性 " + key);
    }
    auto w = qobject_cast<QWidget *>(obj);
    if (key == "左边")
        return QString::number(w->x());
    if (key == "顶边")
        return QString::number(w->y());
    if (key == "宽度")
        return QString::number(w->width());
    if (key == "高度")
        return QString::number(w->height());
    if (key == "可视")
        return w->isHidden() ? "假" : "真";
    if (key == "禁止")
        return w->isEnabled() ? "假" : "真";
    if (key == "标记")
        return w->property("tag").toString();
    if (key == "选中" && qobject_cast<QAbstractButton *>(w))
        return qobject_cast<QAbstractButton *>(w)->isChecked() ? "真" : "假";
    if (auto x = dynamic_cast<range::Properties *>(w))
        if (auto value = x->read(key))
            return *value;
    if (key == "标题" || key == "内容") {
        if (w->isWindow())
            return w->windowTitle();
        if (auto x = qobject_cast<QLabel *>(w))
            return x->text();
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->text();
        if (auto x = qobject_cast<QPlainTextEdit *>(w))
            return x->toPlainText();
        if (auto x = qobject_cast<QLineEdit *>(w))
            return x->text();
        if (auto x = qobject_cast<QComboBox *>(w))
            return x->currentText();
        if (auto x = qobject_cast<QGroupBox *>(w))
            return x->title();
    }
    error("组件属性不可读 " + name + "." + key);
}
void changeMode(const QString &name, QWidget *widget, bool multiline);
void Interface::write(const QString &name, const QString &key, const QString &s) {
    auto obj = get(name);
    if (auto menu = qobject_cast<QAction *>(obj)) {
        bool yes = s == "真" || s.toInt() != 0;
        if (key == "标题")
            menu->setText(s);
        else if (key == "选中")
            checkMenu(menu, yes);
        else if (key == "禁止")
            menu->setDisabled(yes);
        else if (key == "可视")
            menu->setVisible(yes);
        else
            error("菜单属性不可写 " + key);
        if (auto owner = dynamic_cast<Window *>(menu->parent()))
            owner->layoutBody();
        return;
    }
    if (writeAnimation(obj, key, s))
        return;
    if (writeFileControl(obj, key, s))
        return;
    if (writeDateControl(obj, key, s))
        return;
    if (key == "是否允许多行" && controls.value(name).attrs["类型"] == "编辑框")
        return changeMode(name, qobject_cast<QWidget *>(obj), s == "真" || s.toInt() != 0);
    if (auto api = extension(obj); api && api->write(obj, key, s))
        return;
    if (writeExtraControl(obj, key, s))
        return;
    if (writeItems(obj, key, s))
        return;
    if (setPictureProperty(obj, key, s))
        return;
    if (writeList(obj, key, s))
        return;
    if (auto c = dynamic_cast<ColorButton *>(obj); c && key == "颜色")
        return c->set(s.toInt());
    if (auto c = dynamic_cast<Printer *>(obj); c && c->write(key, s))
        return;
    if (auto c = dynamic_cast<Canvas *>(obj); c && c->write(key, s))
        return;
    if (auto tabs = qobject_cast<QTabWidget *>(obj); tabs && key == "现行子夹")
        return tabs->setCurrentIndex(s.toInt());
    if (auto t = qobject_cast<QTimer *>(obj)) {
        if (key == "标记") {
            t->setProperty("tag", s);
            return;
        }
        if (key == "时钟周期") {
            if (s.toInt() > 0)
                t->start(s.toInt());
            else
                t->stop();
            return;
        }
        error("时钟不支持属性 " + key);
    }
    auto w = qobject_cast<QWidget *>(obj);
    bool yes = s == "真" || s.toInt() != 0;
    if (key == "左边")
        return w->move(s.toInt(), w->y());
    if (key == "顶边")
        return w->move(w->x(), s.toInt());
    if (key == "宽度")
        return w->resize(s.toInt(), w->height());
    if (key == "高度")
        return w->resize(w->width(), s.toInt());
    if (key == "可视")
        return w->setVisible(yes);
    if (key == "禁止")
        return w->setDisabled(yes);
    if (key == "标记") {
        w->setProperty("tag", s);
        return;
    }
    if (key == "选中")
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->setChecked(yes);
    if (auto x = dynamic_cast<range::Properties *>(w); x && x->write(key, s))
        return;
    if (key == "标题" || key == "内容") {
        if (w->isWindow())
            return w->setWindowTitle(s);
        if (auto x = qobject_cast<QLabel *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QAbstractButton *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QPlainTextEdit *>(w))
            return x->setPlainText(s);
        if (auto x = qobject_cast<QLineEdit *>(w))
            return x->setText(s);
        if (auto x = qobject_cast<QComboBox *>(w))
            return x->setEditText(s);
        if (auto x = qobject_cast<QGroupBox *>(w))
            return x->setTitle(s);
    }
    error("组件属性不可写 " + name + "." + key);
}

// A legacy text search starts on a byte offset, then steps over the second
// and subsequent bytes of each character. A trail byte can itself be ASCII,
// for example a backslash. The match may end on a partial character.
int textIndex(const QByteArray &data, const QByteArray &pattern, int start, int end, bool reverse = false) {
    if (start >= end)
        return -1;
    if (pattern.isEmpty())
        return 0;
    auto lead = [](char c) {
        return quint8(c) >= 0x81 && quint8(c) <= 0xfe;
    };
    int last = end - pattern.size();
    int run = end, pairs = end;
    while (start <= last) {
        int at = reverse ? data.lastIndexOf(pattern, last) : data.indexOf(pattern, start);
        if (at < start || at > last)
            break;
        // An odd run of lead bytes immediately before the match puts it
        // inside a character. Reuse the run boundary when searching back.
        if (at < run || !reverse) {
            run = at;
            while (run > start && lead(data[run - 1]))
                --run;
        }
        if ((at - run) % 2 == 0) {
            // For adjacent four-byte characters, count lead/digit pairs
            // from the start of the run. Its first lead can be a GBK trail.
            if (at - start < 2 || at > data.size() - 2 || !e::gb18030::fourBytes(data.constData() + at - 2))
                return at;
            if (at < pairs || !reverse) {
                pairs = at - 2;
                while (pairs - start >= 2 && e::gb18030::fourBytes(data.constData() + pairs - 2))
                    pairs -= 2;
                int first = pairs;
                while (first > start && lead(data[first - 1]))
                    --first;
                if ((pairs - first) % 2)
                    pairs += 2;
            }
            if ((at - pairs) % 4 == 0)
                return at;
        }
        if (reverse)
            last = at - 1;
        else
            start = at + 1;
    }
    return -1;
}

// Both SDK split commands keep a leading or interior empty field. A
// delimiter at the end finishes the preceding field without adding one.
Object *splitFields(const QByteArray &input, const QByteArray &separator, i32 limit, bool binary) {
    auto list = new Array(true);
    int start = 0;
    while (start < input.size() && int(list->data.size()) < limit) {
        if (list->data.size() >= 32000000)
            error("分割结果的成员过多");
        int end = separator.isEmpty() ? -1
                  : binary            ? input.indexOf(separator, start)
                                      : textIndex(input, separator, start, input.size());
        list->data.emplace_back();
        if (end != start) {
            auto part = input.mid(start, end < 0 ? -1 : end - start);
            list->data.back().object = binary ? new Text(std::move(part)) : fromAnsi(part);
        }
        if (end < 0)
            break;
        start = end + separator.size();
    }
    list->dims.push_back(int(list->data.size()));
    return list;
}
} // namespace

extern "C" {
i32 e_system_language() {
    const auto locale = QLocale::system();
    if (locale.language() == QLocale::Japanese)
        return 4;
    if (locale.language() != QLocale::Chinese)
        return 2;
    return locale.script() == QLocale::TraditionalChineseScript ? 3 : 1;
}
i32 e_os_version_part(i32 part) {
    const auto os = QOperatingSystemVersion::current();
    if (part == 1)
        return os.majorVersion();
    if (part == 2)
        return os.minorVersion();
    if (part == 3)
        return os.microVersion();
    return -1;
}
i32 e_platform_version(i32 detail) {
#if defined(Q_OS_WIN)
    if (!detail)
        return 3;
    auto os = QOperatingSystemVersion::current();
    bool workstation = true;
    OSVERSIONINFOEXW info{};
    info.dwOSVersionInfoSize = sizeof info;
    info.wProductType = VER_NT_WORKSTATION;
    workstation =
        VerifyVersionInfoW(&info, VER_PRODUCT_TYPE, VerSetConditionMask(0, VER_PRODUCT_TYPE, VER_EQUAL));
    if (os.majorVersion() >= 10)
        return workstation ? 5 : 6;
    if (os.majorVersion() == 6 && os.minorVersion() >= 0 && os.minorVersion() <= 3) {
        static const int versions[][2] = {{13, 14}, {12, 11}, {10, 9}, {8, 7}};
        return versions[os.minorVersion()][workstation];
    }
    return 3;
#elif defined(Q_OS_LINUX)
    Q_UNUSED(detail)
    return 4;
#else
    Q_UNUSED(detail)
    // The legacy enum has no macOS value.
    return 0;
#endif
}
void e_start(i32 argc, char **argv) {
    e::configureDisplay();
#ifdef Q_OS_WIN
    _setmode(_fileno(stdout), _O_BINARY);
#endif
    uptime.start();
    workingRoot = qEnvironmentVariable("ECC_RUN_DIRECTORY");
    qunsetenv("ECC_RUN_DIRECTORY");
    arguments.clear();
#ifdef Q_OS_WIN
    auto wide = e::windowsArguments();
    if (!wide.isEmpty()) {
        std::vector<wchar_t> path(32768);
        auto n = GetModuleFileNameW(nullptr, path.data(), DWORD(path.size()));
        program = QFileInfo(n > 0 && n < path.size() ? QString::fromWCharArray(path.data(), int(n))
                                                     : wide.first());
        arguments = wide.mid(1);
        return;
    }
#endif
    if (argc)
        program = QFileInfo(QString::fromLocal8Bit(argv[0]));
    for (int i = 1; i < argc; ++i)
        arguments.append(QString::fromLocal8Bit(argv[i]));
}
QFunctionPointer e_native_symbol(const char *library, const char *symbol) {
    thread_local QMap<QPair<QByteArray, QByteArray>, QFunctionPointer> resolved;
    auto key = qMakePair(QByteArray(library), QByteArray(symbol));
    if (resolved.contains(key))
        return resolved.value(key);
    auto filename = QString::fromUtf8(library);
    QLibrary lib(filename);
    lib.setLoadHints(QLibrary::PreventUnloadHint);
    auto fn = lib.resolve(symbol);
    if (!fn)
        error("无法解析外部命令 " + filename + " · " + QString::fromUtf8(symbol) + "  " +
              lib.errorString());
#ifdef Q_OS_WIN
    fn = bufferApi(fn, symbol);
#endif
    resolved.insert(key, fn);
    return fn;
}
const char *e_native_bytes(const Object *value) {
    return value ? static_cast<const Text *>(value)->data.constData() : "";
}
Object *e_native_string(const char *value, i32 ansiText) {
    if (!value)
        return new Text({});
    return ansiText ? text(decode(value)) : text(value);
}
Object *e_arguments() {
    return stringArray(arguments);
}
Object *e_program_path() {
    return text(QDir::toNativeSeparators(program.absoluteFilePath()));
}
Object *e_host_name() {
    return text(QSysInfo::machineHostName());
}
Object *e_directory(i32 kind) {
    if (kind == 65)
        return text(QDir::toNativeSeparators(workingRoot.isEmpty() ? program.absolutePath() : workingRoot));
    if (kind == 66)
        return text(program.fileName());
    return text(QDir::toNativeSeparators(QDir::currentPath()));
}
Object *e_env(Object *name) {
    return text(qEnvironmentVariable(bytes(name).constData()));
}
i32 e_setenv(Object *name, Object *value) {
    auto k = bytes(name);
    if (k.isEmpty() || k.contains('=') || k.contains('\0'))
        return 0;
    return qputenv(k.constData(), str(value).toLocal8Bit());
}
i32 e_ticks() {
    return i32(uptime.elapsed());
}
static void ensureGui() {
    if (ui.app)
        return;
    static int count = 1;
    static char label[] = "ecc";
    static char *argv[] = {label, nullptr};
    ui.app = std::make_unique<QApplication>(count, argv);
    std::atexit([] { ui.finish(); });
}
i32 e_testing() {
    return arguments.contains("--ecc-test") || ui.options.contains("--ecc-test");
}
i32 e_desktop_ui() {
    if (e_testing())
        return 0;
    ensureGui();
    return 1;
}
i32 e_feedback(const char *target, i32 first, i32 second, i32 synchronous) {
    auto name = QString::fromUtf8(target);
    if (!ui.items.contains(name) || !ui.dispatch.has(name, "反馈事件"))
        return 0;
    auto fn = [name, first, second] {
        QVariantList args{first, second};
        return ui.dispatch.invoke(name, "反馈事件", &args);
    };
    if (synchronous)
        return fn();
    QTimer::singleShot(0, ui.get(name), [fn] { fn(); });
    return 0;
}
i32 e_media_command(i32 op) {
    return mediaControl(op);
}
i32 e_play(i32 command, i32 times, i32 delay, const char *feedback, const char *types,
           Object *const *tracks) {
    ensureGui();
    QVector<Track> list;
    for (int i = 0; types[i]; ++i) {
        auto add = [&](Object *value) {
            if (types[i] == 'b' || types[i] == 'B')
                list.append(Track{QString{}, bytes(value)});
            else
                list.append(Track{str(value).replace('\\', '/'), {}});
        };
        if (types[i] == 'B' || types[i] == 'T') {
            if (auto array = dynamic_cast<Array *>(tracks[i]))
                for (const auto &slot : array->data)
                    add(slot.object);
        } else
            add(tracks[i]);
    }
    std::function<void(int)> callback;
    if (feedback) {
        auto name = QByteArray(feedback);
        callback = [name](int percent) {
            e_feedback(name.constData(), percent, 0, 1);
        };
    }
    bool mp3 = command == 431 || command == 643;
    return playTracks(mp3, std::move(list), times, command == 416 ? qBound(0, delay, 1000000) * 100 : 0,
                      command == 643 ? delay : 0, std::move(callback));
}
Object *e_clipboard_text() {
    ensureGui();
    return text(QApplication::clipboard()->text());
}
i32 e_desktop(i32 op, Object *value) {
    ensureGui();
    switch (op) {
        case 178:
            QApplication::clipboard()->setText(str(value));
            return 1;
        case 179: {
            auto types = QApplication::clipboard()->mimeData();
            return types && types->hasText();
        }
        case 180:
            QApplication::clipboard()->clear();
            break;
        case 181:
        case 182:
        case 185: {
            auto screen = QApplication::primaryScreen();
            if (!screen)
                return 0;
            if (op == 185)
                return 1 << qBound(0, screen->depth(), 24);
            return op == 181 ? screen->size().width() : screen->size().height();
        }
        case 183:
            return QCursor::pos().x();
        case 184:
            return QCursor::pos().y();
        case 193:
            QApplication::beep();
            break;
        case 413:
            QApplication::setOverrideCursor(Qt::WaitCursor);
            break;
        case 414:
            QApplication::restoreOverrideCursor();
            break;
        case 453:
            return colorValue(QApplication::palette().color(QPalette::Window));
    }
    return 0;
}
void e_pump() {
    if (QCoreApplication::instance())
        QCoreApplication::processEvents();
}
void e_delay(i32 n) {
    if (n > 0)
        QThread::msleep(n);
}
i32 e_run_command(Object *command, i32 wait, i32 display) {
    auto args = QProcess::splitCommand(str(command));
    if (args.isEmpty())
        return 0;
    auto name = args.takeFirst();
    QProcess child;
    child.setProgram(name);
    child.setArguments(args);
    child.setProcessChannelMode(QProcess::ForwardedChannels);
#ifdef Q_OS_WIN
    if (display)
        child.setCreateProcessArgumentsModifier([display](QProcess::CreateProcessArguments *p) {
            p->startupInfo->dwFlags |= 1;
            p->startupInfo->wShowWindow = WORD(display);
        });
#else
    Q_UNUSED(display)
#endif
    if (!wait)
        return child.startDetached();
    child.start();
    return child.waitForStarted() && child.waitForFinished(-1);
}
Object *e_file_read(Object *path) {
    constexpr int limit = 512 * 1024 * 1024;
    auto filename = str(path).replace('\\', '/');
#ifdef Q_OS_WIN
    if (filename.endsWith(".lnk", Qt::CaseInsensitive))
        return new Text(winfile::readLocal(winfile::localPath(filename), limit));
#endif
    QFile f(filename);
    if (!f.open(QIODevice::ReadOnly) || f.size() > limit)
        return new Text({});
    return new Text(f.readAll());
}
i32 e_file_write(Object *path, Object *data) {
    auto filename = str(path).replace('\\', '/');
    auto content = bytes(data);
#ifdef Q_OS_WIN
    if (filename.endsWith(".lnk", Qt::CaseInsensitive))
        return winfile::saveShortcut(filename, content);
#endif
    QSaveFile f(filename);
    return f.open(QIODevice::WriteOnly) && f.write(content) == content.size() && f.commit();
}
Object *e_retain(Object *o) {
    return retain(o);
}
Object *e_copy(Object *o) {
    return copyObject(o);
}
Object *e_record(i32 count, const char *kinds, void **table, i32 methods, Record::Destructor destroy) {
    return new Record(count, kinds, table, methods, destroy);
}
void *e_field(Record *r, i32 index) {
    if (!r || index < 0 || index >= int(r->fields.size()))
        error("无效的成员引用");
    return &r->fields[index];
}
void *e_virtual(Record *r, i32 index) {
    if (!r || index < 0 || index >= r->methods || !r->vtable[index])
        error("无效的对象方法");
    return r->vtable[index];
}
void e_release(Object *o) {
    release(o);
}
void e_store(Object **dst, Object *src) {
    retain(src);
    release(*dst);
    *dst = src;
}
Object *e_literal(const char *ptr, i32 size) {
    return new Text(QByteArray(ptr, size));
}
Object *e_cat(Object *a, Object *b) {
    if ((a && !static_cast<Text *>(a)->original.isNull()) ||
        (b && !static_cast<Text *>(b)->original.isNull()))
        return fromAnsi(ansiBytes(a) + ansiBytes(b));
    return new Text(bytes(a) + bytes(b));
}
Object *e_int_text(i64 n) {
    return text(QString::number(qlonglong(n)));
}
Object *e_real_text(double d) {
    return text(QString::number(d, 'g', 15));
}
Object *e_bool_text(i32 b) {
    return text(b ? "真" : "假");
}
i32 e_binary_cmp(Object *a, Object *b) {
    return bytes(a).compare(bytes(b));
}
i32 e_cmp(Object *a, Object *b) {
    return ansiBytes(a).compare(ansiBytes(b));
}
i32 e_similar(Object *a, Object *b) {
    return bytes(a).startsWith(bytes(b));
}
double e_to_number(Object *a) {
    auto b = bytes(a).trimmed();
    return std::strtod(b.constData(), nullptr);
}
i64 e_parse_long(Object *value) {
    // The original long integer conversion consumes a decimal prefix and
    // accepts both full-width and ASCII digits. Overflow wraps at 64 bits.
    const auto s = str(value).trimmed();
    int i = 0;
    const bool negative = s.startsWith('-') || s.startsWith(QChar(0xff0d));
    if (negative || s.startsWith('+') || s.startsWith(QChar(0xff0b)))
        ++i;
    quint64 result = 0;
    for (; i < s.size(); ++i) {
        int c = s.at(i).unicode();
        if (c >= 0xff10 && c <= 0xff19)
            c -= 0xfee0;
        if (c < '0' || c > '9')
            break;
        result = result * 10 + quint64(c - '0');
    }
    if (negative)
        result = quint64(0) - result;
    return result > quint64(INT64_MAX) ? -1 - i64(~result) : i64(result);
}
i64 e_integer(double x) {
    if (!std::isfinite(x) || x >= 9223372036854775808.0 || x < -9223372036854775808.0)
        error("整数转换超出范围");
    return i64(x);
}
i64 e_divide(i64 a, i64 b, i32 mod) {
    if (!b)
        error("除数不能为零");
    if (a == std::numeric_limits<i64>::min() && b == -1)
        return mod ? 0 : a;
    return mod ? a % b : a / b;
}
double e_math(i32 op, double x, double y) {
    switch (op) {
        case 22:
            return (x > 0) - (x < 0);
        case 23:
            return std::abs(x);
        case 24:
            return std::floor(x);
        case 25:
            return std::trunc(x);
        case 26: {
            auto scale = std::pow(10.0, std::clamp(y, -300., 300.));
            return std::round(x * scale) / scale;
        }
        case 27:
            return std::pow(x, y);
        case 28:
            return std::sqrt(x);
        case 29:
            return std::sin(x);
        case 30:
            return std::cos(x);
        case 31:
            return std::tan(x);
        case 32:
            return std::atan(x);
        case 33:
            return std::log(x);
        case 34:
            return std::exp(x);
        default:
            error("未知数学命令");
    }
}
static std::mt19937 rng{std::random_device{}()};
void e_seed(i32 n) {
    rng.seed(n);
}
i32 e_finite(double x) {
    return std::isfinite(x);
}
i32 e_rand(i32 low, i32 high) {
    if (low > high)
        std::swap(low, high);
    return std::uniform_int_distribution<i32>(low, high)(rng);
}
i32 e_os_rand(i32 low, i32 high) {
    if (low > high)
        std::swap(low, high);
    return std::uniform_int_distribution<i32>(low, high)(*QRandomGenerator::system());
}
void e_print(Object *value, i32 end) {
    auto b = bytes(value);
    std::fwrite(b.data(), 1, size_t(b.size()), stdout);
    if (end)
        std::fputc('\n', stdout);
    std::fflush(stdout);
}
void e_console(Object *value, i32 device) {
    auto out = device == 2 ? stderr : stdout;
#ifdef Q_OS_WIN
    HANDLE handle = GetStdHandle(device == 2 ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode = 0, n = 0;
    if (GetConsoleMode(handle, &mode)) {
        auto line = str(value);
        WriteConsoleW(handle, line.utf16(), DWORD(line.size()), &n, nullptr);
        return;
    }
#endif
    auto b = bytes(value);
    std::fwrite(b.constData(), 1, size_t(b.size()), out);
    std::fflush(out);
}
Object *e_console_input(i32 echo) {
#ifdef Q_OS_WIN
    auto input = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0, n = 0;
    if (GetConsoleMode(input, &mode)) {
        bool quiet = !echo && SetConsoleMode(input, (mode | ENABLE_LINE_INPUT) & ~ENABLE_ECHO_INPUT);
        wchar_t buf[2050];
        bool ok = ReadConsoleW(input, buf, 2050, &n, nullptr);
        if (quiet)
            SetConsoleMode(input, mode);
        if (!ok)
            return text("");
        while (n && (buf[n - 1] == '\r' || buf[n - 1] == '\n'))
            --n;
        return text(QString::fromWCharArray(buf, int(qMin<DWORD>(2048, n))));
    }
#else
    termios mode{};
    bool quiet = !echo && tcgetattr(STDIN_FILENO, &mode) == 0;
    if (quiet) {
        auto settings = mode;
        settings.c_lflag &= ~ECHO;
        quiet = tcsetattr(STDIN_FILENO, TCSANOW, &settings) == 0;
    }
#endif
    QByteArray inputBytes;
    for (int c; (c = std::getc(stdin)) != EOF && c != '\n';)
        if (inputBytes.size() < 8192)
            inputBytes += char(c);
#ifndef Q_OS_WIN
    if (quiet)
        tcsetattr(STDIN_FILENO, TCSANOW, &mode);
#endif
    if (inputBytes.endsWith('\r'))
        inputBytes.chop(1);
    return text(QString::fromUtf8(inputBytes).left(2048));
}
void e_check(i32 failed, const char *location) {
    if (failed)
        std::fprintf(stderr, "%s  检查条件未成立\n", location);
}
i32 e_len(Object *s, i32 binary) {
    return binary ? bytes(s).size() : ansiBytes(s).size();
}
Object *e_slice(Object *s, i32 pos, i32 length, i32 op) {
    auto x = ansiBytes(s);
    if (length <= 0 || pos <= 0 || x.isEmpty())
        return nullptr;
    if (op == 78)
        pos = qMax(1, x.size() - length + 1);
    if (pos > x.size())
        return nullptr;
    return fromAnsi(x.mid(pos - 1, length));
}
// Legacy 到文本 reads a zero-terminated byte string, even for a boxed
// byte set. Keep the original bytes up to that point for split GBK pairs.
static Object *binaryAsText(const QByteArray &data) {
    int end = data.indexOf('\0');
    if (end == 0 || data.isEmpty())
        return nullptr;
    return fromAnsi(end < 0 ? data : data.left(end));
}
Object *e_string(i32 op, Object *s, i32 count) {
    if (op == 90)
        return binaryAsText(bytes(s));
    if (op == 102) {
        auto data = ansiBytes(s);
        return data.isEmpty() ? nullptr : new Text(std::move(data));
    }
    auto x = str(s);
    switch (op) {
        case 80:
            return quint8(count) ? fromAnsi(QByteArray(1, char(count))) : nullptr;
        case 84:
            return text(x.toUpper());
        case 85:
            return text(x.toLower());
        case 86:
        case 87:
            for (auto &c : x) {
                int code = c.unicode();
                if (op == 86 && code >= 33 && code <= 126)
                    c = QChar(code + 0xfee0);
                else if (op == 86 && code == 32)
                    c = QChar(0x3000);
                else if (op == 87 && code >= 0xff01 && code <= 0xff5e)
                    c = QChar(code - 0xfee0);
                else if (op == 87 && code == 0x3000)
                    c = ' ';
            }
            return text(x);
        case 91:
            while (x.startsWith(' '))
                x.remove(0, 1);
            break;
        case 92:
            while (x.endsWith(' '))
                x.chop(1);
            break;
        case 93:
            x = x.trimmed();
            break;
        case 94:
            x.remove(' ');
            break;
        case 97:
        case 98:
            if (op == 97)
                x = " ";
            if (count <= 0 || x.isEmpty())
                return nullptr;
            if (qint64(x.size()) * count > 100000000)
                error("重复文本过长");
            return text(x.repeated(count));
        default:
            error("未知文本命令");
    }
    return x.isEmpty() ? nullptr : text(x);
}
i32 e_code(Object *s, i32 pos) {
    auto data = ansiBytes(s);
    // krnln Asc returns a signed byte promoted to a 32-bit integer, even
    // on targets whose plain char type is unsigned.
    return pos < 1 || pos > data.size() ? 0 : qint8(data.at(pos - 1));
}
i32 e_compare(Object *s, Object *t, i32 sensitive) {
    return sensitive ? e_cmp(s, t) : ansi(str(s).toUpper()).compare(ansi(str(t).toUpper()));
}
Object *e_splice(Object *s, i32 pos, i32 n, Object *replacement) {
    auto data = ansiBytes(s);
    if (pos > 0 && pos <= data.size() + 1)
        data.replace(pos - 1, qMax(0, n), ansiBytes(replacement));
    return fromAnsi(data);
}
i32 e_find(Object *s, Object *sub, i32 pos, i32 reverse, i32 insensitive) {
    auto a = ansiBytes(s), b = ansiBytes(sub);
    if (insensitive) {
        a = a.toLower();
        b = b.toLower();
    }
    // 倒找文本 ends just before the supplied position. 倒找字节集
    // instead includes the byte at that position.
    int offset = qMax(pos, 1) - 1;
    int index =
        reverse ? textIndex(a, b, 0, qMin(a.size(), offset), true) : textIndex(a, b, offset, a.size());
    return index < 0 ? -1 : index + 1;
}
Object *e_replace(Object *s, Object *from, Object *to, i32 pos, i32 count, i32 sensitive) {
    auto a = ansiBytes(s), b = ansiBytes(from), c = ansiBytes(to);
    if (b.isEmpty() || !count || pos > a.size())
        return fromAnsi(a);
    auto search = sensitive ? a : a.toLower();
    if (!sensitive)
        b = b.toLower();
    int start = qMax(pos, 1) - 1, copy = 0;
    QByteArray result;
    while (count != 0) {
        auto index = textIndex(search, b, start, a.size());
        if (index < 0)
            break;
        result.append(a.constData() + copy, index - copy);
        result.append(c);
        start = copy = index + b.size();
        if (count > 0)
            --count;
    }
    if (!copy)
        return fromAnsi(a);
    result.append(a.constData() + copy, a.size() - copy);
    return fromAnsi(result);
}
Object *e_array(i32 managed, i32 count, i32 *dims, Object *(*make)()) {
    auto a = new Array(managed);
    a->make = make;
    a->resize(false, count, dims);
    return a;
}
void e_append_texts(Array *dest, Object *value, i32 array) {
    // dest is a fresh one-dimensional temporary. Retain its elements before
    // evaluating another argument, which may change the source variable.
    const auto input = array ? static_cast<const Array *>(value) : nullptr;
    const auto count = input ? input->data.size() : size_t(!array);
    if (dest->data.size() + count > 32000000)
        error("文本数组成员数超出范围");
    auto start = dest->data.size();
    dest->data.resize(start + count);
    for (size_t n = 0; n < count; ++n)
        dest->data[start + n].object = retain(input ? input->data[n].object : value);
    dest->dims[0] = i32(dest->data.size());
}
Object *e_array_text(Array *array) {
    QByteArray data;
    if (array)
        for (const auto &slot : array->data) {
            if (!(slot.value & 255))
                break;
            data.append(char(slot.value & 255));
        }
    return fromAnsi(data);
}
Object *e_array_bytes(Object *object, i32 width, i32 boolean) {
    auto a = static_cast<Array *>(object);
    if (!a)
        return nullptr;
    QByteArray result;
    result.reserve(int(a->data.size()) * width);
    for (auto &slot : a->data) {
        quint64 bits = 0;
        std::memcpy(&bits, &slot, sizeof(bits));
        if (boolean)
            bits &= 1;
        result.append(reinterpret_cast<const char *>(&bits), width);
    }
    return new Text(std::move(result));
}
Object *e_pronunciations(Object *s) {
    auto values = e::pinyin::readings(str(s));
    auto list = new Array(true);
    list->dims.push_back(values.size());
    list->data.resize(values.size());
    for (int i = 0; i < values.size(); ++i)
        list->data[i].object = text(values.at(i));
    return list;
}
i32 e_pronunciation_count(Object *s) {
    return e::pinyin::readings(str(s)).size();
}
Object *e_pinyin(Object *s, i32 index, i32 part) {
    return index < 1 ? nullptr : text(e::pinyin::readings(str(s), part).value(index - 1));
}
i32 e_sound_compare(Object *a, Object *b, i32 southern, i32 option, i32 input) {
    if (input)
        return e::pinyin::inputMatches(str(a), str(b), southern, option);
    return e::pinyin::sameSound(str(a), str(b), southern, option);
}
Object *e_split_bytes(Object *s, Object *sep, i32 limit) {
    return splitFields(bytes(s), bytes(sep), limit, true);
}
void e_clear_array(Object *o) {
    auto a = dynamic_cast<Array *>(o);
    if (!a)
        return;
    for (auto &item : a->data) {
        if (a->managed) {
            auto old = item.object;
            item.object = a->make ? a->make() : nullptr;
            release(old);
        } else
            item.value = 0;
    }
}
void e_resize(Object *o, i32 preserve, i32 count, i32 *dims) {
    if (!o)
        error("没有数组");
    static_cast<Array *>(o)->resize(preserve, count, dims);
}
i32 e_bound(Object *o, i32 dim) {
    auto a = static_cast<Array *>(o);
    // A runtime zero uses the same first dimension as an omitted index.
    if (!dim)
        dim = 1;
    return a && dim >= 1 && dim <= int(a->dims.size()) ? a->dims[dim - 1] : 0;
}
i32 e_count(Object *o, i32 dim) {
    if (dim)
        return e_bound(o, dim);
    return o ? i32(static_cast<Array *>(o)->data.size()) : 0;
}
void *e_slot(Object *o, i32 count, i32 *indices) {
    if (!o)
        error("没有数组");
    auto a = static_cast<Array *>(o);
    if (count == 1 && indices[0] >= 1 && indices[0] <= int(a->data.size()))
        return &a->data[indices[0] - 1];
    if (count != int(a->dims.size()))
        error("数组维数不匹配");
    size_t pos = 0;
    for (int i = 0; i < count; ++i) {
        int index = indices[i];
        if (index < 1 || index > a->dims[i])
            error(QString("数组下标 %1 越界，有效范围 1 到 %2").arg(index).arg(a->dims[i]));
        pos = pos * a->dims[i] + (index - 1);
    }
    return &a->data[pos];
}
static size_t insertSlots(Array *a, i32 pos, size_t count) {
    if (!a)
        error("没有数组");
    if (pos == 0)
        pos = int(a->data.size()) + 1;
    if (pos < 1 || pos > int(a->data.size()) + 1)
        error("插入位置越界");
    if (a->data.size() + count > 32000000)
        error("数组成员数超出范围");
    auto start = size_t(pos - 1);
    a->data.insert(a->data.begin() + start, count, Array::Slot{});
    a->dims.assign(1, i32(a->data.size()));
    return start;
}
void *e_insert(Object *o, i32 pos) {
    auto a = static_cast<Array *>(o);
    auto start = insertSlots(a, pos, 1);
    return &a->data[start];
}
void e_insert_array(Array *a, i32 pos, const Array *source) {
    if (!source || !a || source->managed != a->managed)
        error("数组成员类型不匹配");
    const size_t count = source->data.size();
    const size_t start = insertSlots(a, pos, count);
    // For self-insertion the original suffix now follows the gap. Read
    // from the two intact ranges, never from a slot we just filled.
    for (size_t i = 0; i < count; ++i) {
        const auto &item = source->data[source == a && i >= start ? i + count : i];
        auto &dest = a->data[start + i];
        if (a->managed)
            dest.object = copyObject(item.object);
        else
            dest = item;
    }
}
i32 e_remove(Object *o, i32 pos, i32 count) {
    auto a = static_cast<Array *>(o);
    if (!a || pos < 1 || pos > int(a->data.size()) + 1)
        error("删除位置越界");
    int first = pos - 1;
    int n = std::clamp<int>(count, 0, int(a->data.size()) - first);
    a->releaseRange(size_t(first), size_t(first + n));
    a->data.erase(a->data.begin() + first, a->data.begin() + first + n);
    a->dims.assign(1, i32(a->data.size()));
    return n;
}
void e_sort(Object *o, i32 kind, i32 asc) {
    auto a = static_cast<Array *>(o);
    if (!a)
        error("没有数组");
    const auto less = [kind](const Array::Slot &p, const Array::Slot &q) {
        switch (kind) {
            case e::ir::Text:
                return e_cmp(p.object, q.object) < 0;
            case e::ir::Byte:
                return loadValue<quint8>(&p) < loadValue<quint8>(&q);
            case e::ir::Short:
                return loadValue<qint16>(&p) < loadValue<qint16>(&q);
            case e::ir::Int:
                return loadValue<i32>(&p) < loadValue<i32>(&q);
            case e::ir::Long:
                return p.value < q.value;
            default: {
                // Keep a strict ordering even when an expression produced NaN.
                double x = kind == e::ir::Float ? loadValue<float>(&p) : loadValue<double>(&p);
                double y = kind == e::ir::Float ? loadValue<float>(&q) : loadValue<double>(&q);
                return x < y || (std::isnan(y) && !std::isnan(x));
            }
        }
    };
    std::sort(a->data.begin(), a->data.end(),
              [&](const Array::Slot &p, const Array::Slot &q) { return asc ? less(p, q) : less(q, p); });
}
Object *e_split(Object *s, Object *sep, i32 limit) {
    return splitFields(ansiBytes(s), ansiBytes(sep), limit, false);
}
void e_exit(i32 code) {
    endProgram(code);
}

void e_core_init(i32 argc, char **argv) {
    // A non-GUI project still needs Qt's plugin search paths and event
    // dispatcher, e.g. for database drivers and asynchronous components.
    static int count = argc;
    static QCoreApplication app(count, argv);
}
void e_ui_init(i32 argc, char **argv, const char *forms) {
    static int count = argc;
    ui.app = std::make_unique<QApplication>(count, argv);
    std::atexit([] { ui.finish(); });
    ui.options = e::applicationArguments().mid(1);
    for (auto item : QJsonDocument::fromJson(forms).array()) {
        auto f = item.toObject();
        auto window = f["名称"].toString();
        ui.registerWindow(window, f);
        if (ui.start.isEmpty() || window == "_启动窗口")
            ui.start = window;
    }
}
static void constructControl(const QString &name) {
    auto window = name.section('.', 0, 0);
    auto design = ui.controls.value(name);
    auto c = design.attrs;
    auto kind = c["类型"].toString();
    if (kind == "菜单")
        return;
    auto title = c["标题"].toString();
    auto w = ui.forms.value(window)->client();
    QWidget *parent = w;
    QPoint shift;
    if (design.parent != window) {
        auto target = ui.get(design.parent);
        if (auto box = qobject_cast<QWidget *>(target))
            parent = box;
        if (auto tabs = qobject_cast<QTabWidget *>(target)) {
            if (auto page = tabs->widget(design.page)) {
                parent = page;
                shift = ui.controls.value(design.parent).attrs["类型"] == "高级选择夹"
                            ? page->mapTo(tabs, QPoint())
                            : QPoint(2, tabs->tabBar()->sizeHint().height());
            }
        }
    }
    QWidget *control = nullptr;
    if (kind == "按钮") {
        control = new QPushButton(title, w);
    } else if (kind == "选择夹") {
        auto tabs = new QTabWidget(w);
        for (auto label : c["页标题"].toArray())
            tabs->addTab(new QWidget(tabs), label.toString());
        int count = 1;
        for (auto child : c["子组件编号"].toArray())
            if (child.toDouble() == 0)
                ++count;
        while (tabs->count() < count)
            tabs->addTab(new QWidget(tabs), "子夹" + QString::number(tabs->count() + 1));
        tabs->setCurrentIndex(c["现行子夹"].toInt());
        control = tabs;
    } else if (kind == "标签") {
        control = makePicture(kind, c, w, ui.options.contains("--ecc-test"));
    } else if (kind == "选择框")
        control = new QCheckBox(title, w);
    else if (kind == "单选框")
        control = new QRadioButton(title, w);
    else if (kind == "分组框")
        control = new QGroupBox(title, w);
    else if (range::supports(kind))
        control = range::make(kind, c, w);
    else if (kind == "画板")
        control = new Canvas(c, w);
    else if (kind == "打印机")
        control = new Printer(c, w, ui.options);
    else if (kind == "颜色选择器") {
        auto button = new ColorButton(w);
        button->set(c["颜色"].toInt());
        control = button;
    } else if (kind == "图片框" || kind == "图形按钮" || kind == "超级链接框") {
        control = makePicture(kind, c, w, ui.options.contains("--ecc-test"));
    } else if (kind == "时钟") {
        auto timer = new QTimer(w);
        timer->setObjectName(c["名称"].toString());
        if (c["时钟周期"].toInt() > 0)
            timer->start(c["时钟周期"].toInt());
        timer->setProperty("tag", c["标记"].toString());
        ui.items[name] = timer;
        return;
    } else
        control = makeDateControl(kind, c, w);
    if (!control)
        control = makeExtension(kind, c, w);
    if (kind == "状态条")
        c["_ecc_resizable"] = bool(ui.designs.value(window)["边框"].toInt(2) & 1);
    if (!control)
        control = makeExtraControl(kind, c, w);
    if (!control)
        control = makeListControl(kind, c, w);
    if (!control)
        control = makeItems(kind, c, w);
    if (!control)
        control = makeAnimation(kind, c, w, ui.options.contains("--ecc-test"));
    if (!control)
        control = makeFileControl(kind, c, w);
    if (!control)
        error("未知组件类型 " + kind);
    if (parent != w)
        control->setParent(parent);
    control->setObjectName(c["名称"].toString());
    control->setGeometry(c["左边"].toInt() - shift.x(), c["顶边"].toInt() - shift.y(),
                         qBound(1, c["宽度"].toInt(), 16384), qBound(1, c["高度"].toInt(), 16384));
    control->setProperty("tag", c["标记"].toString());
    if (c.contains("数据源"))
        control->setProperty("_ecc_source", c["数据源"].toString());
    if (c.contains("数据列"))
        control->setProperty("_ecc_column", c["数据列"].toVariant().toString());
    if (c.contains("字体数据")) {
        auto font = QByteArray::fromHex(c["字体数据"].toString().toLatin1());
        control->setProperty("_ecc_font", font);
        control->setFont(logFont(font, control->font()));
    }
    if ((kind == "按钮" || kind == "选择框" || kind == "单选框") && c.contains("图片"))
        setPictureData(control, "图片", QByteArray::fromBase64(c["图片"].toString().toLatin1()));
    control->setHidden(design.temporary || kind == "打印机" || kind == "超级菜单" || kind == "脚本组件" ||
                       kind == "客户" || kind == "服务器" || kind == "数据报" || kind == "通用提供者" ||
                       kind == "数据库提供者" || kind == "外部数据提供者" || kind == "通用对话框" ||
                       kind == "动画物体" || !c["可视"].toBool(true));
    control->setDisabled(c["禁止"].toBool(false));
    if (auto b = qobject_cast<QAbstractButton *>(control))
        b->setChecked(c["选中"].toBool(false));
    ui.items[name] = control;
}
static void constructWindow(const QString &window) {
    auto f = ui.designs.value(window);
    auto shell = new Window(f);
    shell->retired = [window] {
        ui.retire(window);
    };
    ui.forms[window] = shell;
    ui.items[window] = shell;
    auto menus = shell->menus(f["组件"].toArray());
    for (auto it = menus.constBegin(); it != menus.constEnd(); ++it)
        ui.items[it.key()] = it.value();
    for (auto &name : ui.order.value(window))
        constructControl(name);
}
i32 e_window_message(const char *name, i32 message, i32 first, i32 second, i32 post) {
    auto widget = qobject_cast<QWidget *>(ui.get(QString::fromUtf8(name)));
    if (!widget)
        return 0;
    auto handle = [=]() -> i32 {
        if (auto result = editMessage(widget, message, first, second))
            return *result;
        switch (message) {
            case 0:
                return 0;
            case 7:
                widget->setFocus();
                return 0;
            case 10:
                widget->setEnabled(first != 0);
                return 0;
            case 14: {
                if (auto label = qobject_cast<QLabel *>(widget))
                    return ansi(label->text()).size();
                if (auto value = readEditBox(widget, "内容"))
                    return ansi(*value).size();
                if (auto edit = qobject_cast<QLineEdit *>(widget))
                    return ansi(edit->text()).size();
                return ansi(widget->windowTitle()).size();
            }
            case 15:
                widget->repaint();
                return 0;
            case 16:
                widget->close();
                return 0;
            case 24:
                widget->setVisible(first != 0);
                return 0;
            case 161:
                if (first == 2) {
                    auto win = widget->window()->windowHandle();
                    return win && win->startSystemMove();
                }
                break;
            case 245:
                if (auto button = qobject_cast<QAbstractButton *>(widget))
                    button->click();
                return 0;
        }
#ifdef Q_OS_WIN
        return i32(SendMessageW(reinterpret_cast<HWND>(widget->winId()), UINT(message), WPARAM(first),
                                LPARAM(second)));
#else
        Q_UNUSED(second);
        return 0;
#endif
    };
    if (!post)
        return handle();
    QTimer::singleShot(0, widget, [handle] { handle(); });
    return 1;
}
i32 e_window_shape(const char *name, Object *data, i32 file, i32 transparent) {
    auto w = qobject_cast<QWidget *>(ui.get(QString::fromUtf8(name)));
    if (!w)
        return 0;
    QByteArray content;
    if (file) {
        QFile f(str(data).replace('\\', '/'));
        if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
            return 0;
        content = f.readAll();
    } else
        content = bytes(data);
    auto image = decodeImage(content).convertToFormat(QImage::Format_ARGB32);
    if (image.isNull())
        return 0;
    auto key = color(transparent).rgb() & 0xffffff;
    for (int y = 0; y < image.height(); ++y) {
        auto row = reinterpret_cast<QRgb *>(image.scanLine(y));
        for (int x = 0; x < image.width(); ++x)
            if ((row[x] & 0xffffff) == key)
                row[x] = 0;
    }
    w->window()->setMask(QPixmap::fromImage(image).mask());
    return 1;
}
Object *e_control_font(const char *target, const char *key) {
    return controlFont(qobject_cast<QWidget *>(ui.get(QString::fromUtf8(target))), QString::fromUtf8(key));
}
void e_control_set_font(const char *target, const char *key, Object *value) {
    setControlFont(qobject_cast<QWidget *>(ui.get(QString::fromUtf8(target))), QString::fromUtf8(key),
                   value);
}
void e_visit(const char *target) {
    visitLink(ui.get(QString::fromUtf8(target)));
}
Object *e_get_bytes(const char *target, const char *key) {
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj); api && api->readBytes)
        if (auto data = api->readBytes(obj, QString::fromUtf8(key)))
            return new Text(*data);
    if (auto data = pictureData(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto data = listBytes(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto data = extraBytes(obj, QString::fromUtf8(key)))
        return new Text(*data);
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return new Text(canvas->sheet.background);
    if (auto value = animationBytes(obj, QString::fromUtf8(key)))
        return new Text(*value);
    return new Text(readItemBytes(obj, QString::fromUtf8(key)));
}
void e_put_bytes(const char *target, const char *key, Object *value) {
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj);
        api && api->writeBytes && api->writeBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (setPictureData(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (setListBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (writeExtraBytes(obj, QString::fromUtf8(key), bytes(value)))
        return;
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return canvas->setPicture(bytes(value));
    if (writeAnimation(obj, QString::fromUtf8(key), bytes(value)))
        return;
    writeItemBytes(obj, QString::fromUtf8(key), bytes(value));
}
Object *e_get(const char *name, const char *key) {
    return text(ui.read(QString::fromUtf8(name), QString::fromUtf8(key)));
}
void e_put(const char *name, const char *key, Object *value) {
    ui.write(QString::fromUtf8(name), QString::fromUtf8(key), str(value));
}
void e_bind(const char *target, const char *event, EventFunction handler) {
    ui.dispatch.handlers[QString::fromUtf8(target)][QString::fromUtf8(event)] = handler;
}
static void bindEvent(const QString &name, const QString &evt, EventHandler handler) {
    auto func = [handler] {
        handler(nullptr);
    };
    auto obj = ui.get(name);
    if (auto menu = qobject_cast<QAction *>(obj); menu && evt == "被选择") {
        QObject::connect(menu, &QAction::triggered, menu, func);
        return;
    }
    if (bindFileControl(obj, evt, handler))
        return;
    if (bindDateControl(obj, evt, handler))
        return;
    if (auto api = extension(obj); api && api->bind(obj, evt, handler))
        return;
    if (bindExtraControl(obj, evt, handler))
        return;
    if (bindListControl(obj, evt, handler))
        return;
    if (bindAnimation(obj, evt, handler))
        return;
    if (bindItems(obj, evt, handler))
        return;
    if (auto button = dynamic_cast<ColorButton *>(obj); button && evt == "颜色被改变") {
        button->changed = func;
        return;
    }
    if (evt == "创建完毕" || (evt == "托盘事件" && dynamic_cast<Window *>(obj)) ||
        (evt == "反馈事件" && qobject_cast<QLabel *>(obj)))
        return;
    if (evt == "将被销毁" && !qobject_cast<QWidget *>(obj)) {
        QObject::connect(ui.app.get(), &QCoreApplication::aboutToQuit, obj, func);
        return;
    }
    if (evt == "周期事件") {
        if (auto x = qobject_cast<QTimer *>(obj)) {
            QObject::connect(x, &QTimer::timeout, func);
            return;
        }
    }
    if (auto b = qobject_cast<QAbstractButton *>(obj)) {
        if (evt == "被单击") {
            QObject::connect(b, &QAbstractButton::clicked, func);
            return;
        }
        if (evt == "选中状态被改变") {
            QObject::connect(b, &QAbstractButton::toggled, func);
            return;
        }
    }
    if (evt == "内容被改变") {
        if (auto e = qobject_cast<QLineEdit *>(obj)) {
            QObject::connect(e, &QLineEdit::textChanged, func);
            return;
        }
        if (auto e = qobject_cast<QPlainTextEdit *>(obj)) {
            QObject::connect(e, &QPlainTextEdit::textChanged, func);
            return;
        }
        if (auto e = qobject_cast<QComboBox *>(obj)) {
            QObject::connect(e, &QComboBox::editTextChanged, func);
            return;
        }
    }
    if (evt == "位置被改变") {
        if (auto x = qobject_cast<QAbstractSlider *>(obj)) {
            QObject::connect(x, &QAbstractSlider::valueChanged, func);
            return;
        }
    }
    if (evt == "子夹被改变") {
        if (auto x = qobject_cast<QTabWidget *>(obj)) {
            QObject::connect(x, &QTabWidget::currentChanged, func);
            return;
        }
    }
    static const QStringList events =
        QString(
            "鼠标左键被按下 鼠标左键被放开 被双击 鼠标右键被按下 鼠标右键被放开 鼠标位置被移动 获得焦点 失去焦点 按下某键 放开某键 字符输入 滚轮被滚动 被显示 被隐藏 位置被改变 尺寸被改变 被激活 被取消激活 首次激活 空闲 可否被关闭 窗口可否被关闭 将被销毁 绘画 被单击")
            .split(' ');
    if (auto w = qobject_cast<QWidget *>(obj); w && events.contains(evt)) {
        auto &filter = ui.events[obj];
        if (!filter)
            filter = new Events(w);
        filter->bind(evt, handler);
        return;
    }
    error("无法绑定事件 " + name + "." + evt);
}
const char *e_event_source() {
    return ui.dispatch.current();
}
i32 e_same_native(const NativeObject *a, const NativeObject *b) {
    return a == b || (a && b && a->same(b));
}
i32 e_same_widget(const char *a, const char *b) {
    return a == b || (a && b && std::strcmp(a, b) == 0);
}
i32 e_transfer(const char *source, const char *destination) {
    if (!source)
        return 0;
    const auto key = QString::fromUtf8(source);
    const auto window = key.section('.', 0, 0);
    if (ui.designs.contains(key)) {
        ui.dispatch.reset(key);
        for (auto &name : ui.order.value(window))
            if (ui.items.contains(name))
                ui.dispatch.attach(name, bindEvent);
        return 1;
    }
    auto first = ui.controls.constFind(key);
    if (first == ui.controls.cend())
        return 0;
    const auto target = QString::fromUtf8(destination);
    if (destination) {
        auto second = ui.controls.constFind(target);
        if (second == ui.controls.cend() || window != target.section('.', 0, 0) ||
            first->attrs["类型"] != second->attrs["类型"])
            return 0;
    }
    if (!ui.dispatch.redirect(key, target))
        return 0;
    if (ui.forms.contains(window)) {
        // A previous transfer may point at the newly changed destination.
        // Only connect events missing from the original binding.
        for (auto &name : ui.order.value(window))
            if (ui.items.contains(name))
                ui.dispatch.attach(name, bindEvent);
    }
    return 1;
}
i32 e_copy_widget(const char *source, const char **out, const char *kind) {
    if (!source || !out)
        return 0;
    const auto key = QString::fromUtf8(source);
    auto design = ui.controls.value(key);
    auto type = design.attrs["类型"].toString();
    if (type.isEmpty() || type != QString::fromUtf8(kind) || type == "菜单" || type == "选择夹" ||
        type == "高级选择夹")
        return 0;
    auto window = key.section('.', 0, 0);
    bool loaded = ui.forms.contains(window);
    if (loaded && !ui.items.contains(key))
        return 0;
    if (ui.controls.size() >= 65536)
        return 0;
    QString name = window + ".#" + QString::number(++ui.copies);
    design.temporary = loaded;
    // Copies have distinct identities but report their source component's name.
    ui.declared[window].append(name);
    ui.controls.insert(name, design);
    ui.order[window].append(name);
    ui.dispatch.redirect(name, key);
    if (loaded) {
        constructControl(name);
        if (auto view = qobject_cast<QWidget *>(ui.items.value(name)))
            if (auto origin = qobject_cast<QWidget *>(ui.items.value(key)))
                view->stackUnder(origin);
        ui.dispatch.attach(name, bindEvent);
    }
    *out = ui.dispatch.identity(name);
    return 1;
}
i32 e_control_handle(const char *target) {
    return controlHandle(ui.get(QString::fromUtf8(target)));
}
Object *e_widget_identity(const char *target, i32 kind) {
    auto path = QString::fromUtf8(target);
    if (ui.designs.contains(path))
        return text(kind ? QStringLiteral("窗口") : QString{});
    const auto &attrs = ui.controls.value(path).attrs;
    return text(attrs[kind ? "类型" : "名称"].toString());
}
i32 e_widget_search(const char *target, Object *prefix, Object *kind, i32 low, i32 high) {
    const auto parent = QString::fromUtf8(target);
    if (!ui.items.contains(parent))
        return 0;
    const auto window = parent.section('.', 0, 0), name = str(prefix), type = str(kind);
    QSet<QString> descendants{parent};
    if (parent != window) {
        for (const auto &path : ui.order.value(window))
            if (descendants.contains(ui.controls.value(path).parent))
                descendants.insert(path);
    }
    QStringList result;
    for (const auto &path : ui.declared.value(window)) {
        if (path == parent || (parent != window && !descendants.contains(path)))
            continue;
        auto object = ui.items.value(path);
        if (!object)
            continue;
        auto attrs = ui.controls.value(path).attrs;
        if (!name.isEmpty() && !attrs["名称"].toString().startsWith(name))
            continue;
        if (!type.isEmpty() && attrs["类型"].toString() != type)
            continue;
        auto tag = object->property("tag").toString().toInt();
        if (tag >= low && tag <= high)
            result << path;
    }
    if (result.isEmpty())
        return 0;
    do {
        ui.nextSearch = ui.nextSearch == std::numeric_limits<i32>::max() ? 1 : ui.nextSearch + 1;
    } while (ui.searches.contains(ui.nextSearch));
    ui.searches.insert(ui.nextSearch, result);
    return ui.nextSearch;
}
i32 e_widget_matches(i32 handle) {
    return ui.searches.value(handle).size();
}
const char *e_widget_match(i32 handle, i32 index) {
    const auto path = ui.searches.value(handle).value(index);
    return path.isEmpty() || !ui.items.contains(path) ? nullptr : ui.dispatch.identity(path);
}
void e_widget_clear(i32 handle) {
    ui.searches.remove(handle);
}
const char *e_find_widget(const char *target, i32 tag) {
    auto window = QString::fromUtf8(target).section('.', 0, 0);
    for (auto &name : ui.order.value(window)) {
        auto obj = ui.items.value(name);
        if (!obj)
            continue;
        bool ok = false;
        auto current = obj->property("tag").toString().toInt(&ok);
        if (ok && current == tag)
            return ui.dispatch.identity(name);
    }
    error("取标记组件找不到标记 " + QString::number(tag));
}
Object *e_window_snapshot(i32 handle, i32 width, i32 height) {
    // Render only a live program widget, never a native handle or the desktop.
    auto w = handle ? projectWidget(handle) : ui.activeForm();
    static bool rendering = false;
    if (!w || rendering || !w->isVisible() || w->size().isEmpty() || w->width() > 32768 ||
        w->height() > 32768 || qint64(w->width()) * w->height() > 32000000)
        return new Text({});
    QScopedValueRollback<bool> guard(rendering, true);
    QImage surface(w->size(), QImage::Format_RGB32);
    if (surface.isNull())
        return new Text({});
    surface.fill(Qt::white);
    w->render(&surface);
    return new Text(sizedBitmap(surface, width, height));
}
Object *e_open_files(Object *title, Object *filter, i32 selected, Object *directory, i32 keep, i32 handle) {
    if (!ui.app || ui.app->thread() != QThread::currentThread())
        return stringArray({});
    auto parent = handle ? projectWidget(handle) : ui.activeForm();
    if (handle && !parent)
        return stringArray({});
    return stringArray(
        chooseFiles(parent, str(title), str(filter), selected, str(directory), keep, ui.options));
}
i32 e_dialog(const char *target) {
    return openDialog(ui.get(QString::fromUtf8(target)), ui.options);
}
i32 e_created(const char *name) {
    return name && ui.items.contains(QString::fromUtf8(name));
}
i32 e_load_window(const char *target, const char *owner, i32 modal) {
    if (!target)
        return 0;
    auto name = QString::fromUtf8(target);
    auto parent = QString::fromUtf8(owner ? owner : "");
    if (!ui.designs.contains(name) || ui.forms.contains(name) ||
        (!parent.isEmpty() && !ui.forms.contains(parent)))
        return 0;
    constructWindow(name);
    if (name == ui.start)
        ui.started = true;
    auto window = ui.forms.value(name);
    ui.dispatch.attach(name, bindEvent);
    for (auto &key : ui.order.value(name))
        ui.dispatch.attach(key, bindEvent);
    if (!parent.isEmpty()) {
        auto p = ui.forms.value(parent);
        ui.parentNames[name] = parent;
        window->winId();
        p->winId();
        window->windowHandle()->setTransientParent(p->windowHandle());
    }
    bool show = ui.designs[name]["可视"].toBool(true);
    if (modal && show)
        window->setWindowModality(Qt::ApplicationModal);
    if (show)
        window->show();
    ui.dispatch.invoke(name, "创建完毕", nullptr);
    if (show && modal && ui.forms.value(name) == window && !ui.options.contains("--ecc-test")) {
        QEventLoop loop;
        ui.loops[name] = &loop;
        loop.exec();
        if (ui.loops.value(name) == &loop)
            ui.loops.remove(name);
    }
    return 1;
}
void e_tray_icon(const char *target, Object *icon, i32 file, i32 handle, Object *hint) {
    const auto name = QString::fromUtf8(target);
    auto owner = dynamic_cast<Window *>(ui.get(name));
    if (!owner)
        error("置托盘图标需要窗口");
    auto tray = owner->findChild<QSystemTrayIcon *>("_ecc_tray", Qt::FindDirectChildrenOnly);
    if (!icon && !handle) {
        if (tray) {
            tray->hide();
            delete tray;
        }
        return;
    }
    if (ui.options.contains("--ecc-test") || !QSystemTrayIcon::isSystemTrayAvailable())
        return;
    auto data = QByteArray{};
    if (file) {
        QFile f(str(icon).replace('\\', '/'));
        if (!f.open(QIODevice::ReadOnly) || f.size() > 128 * 1024 * 1024)
            return;
        data = f.readAll();
    } else if (icon)
        data = bytes(icon);
    const auto image = handle ? loadedImage(handle) : controlImage(data);
    if (image.isNull())
        return;
    if (!tray) {
        tray = new QSystemTrayIcon(owner);
        tray->setObjectName("_ecc_tray");
        QObject::connect(tray, &QSystemTrayIcon::activated, owner,
                         [name](QSystemTrayIcon::ActivationReason reason) {
                             int code = reason == QSystemTrayIcon::Trigger       ? 1
                                        : reason == QSystemTrayIcon::DoubleClick ? 2
                                        : reason == QSystemTrayIcon::Context     ? 3
                                                                                 : 0;
                             if (!code)
                                 return;
                             QVariantList args{code};
                             ui.dispatch.invoke(name, "托盘事件", &args);
                         });
    }
    tray->setIcon(QIcon(QPixmap::fromImage(image)));
    tray->setToolTip(str(hint));
    tray->show();
}
void e_popup(const char *target, const char *menuName, i32 x, i32 y) {
    auto name = QString::fromUtf8(target);
    auto value = QString::fromUtf8(menuName);
    auto menu = qobject_cast<QAction *>(ui.get(value));
    if (!menu || !menu->menu() || value.section('.', 0, 0) != name.section('.', 0, 0))
        error("弹出菜单需要同一窗口中有子菜单的菜单项");
    auto point = QCursor::pos();
    if (x != INT_MIN)
        point.setX(x);
    if (y != INT_MIN)
        point.setY(y);
    if (!ui.options.contains("--ecc-test"))
        menu->menu()->exec(point);
}
Object *e_tab_text(const char *target, i32 index) {
    auto tabs = qobject_cast<QTabWidget *>(ui.get(QString::fromUtf8(target)));
    if (!tabs)
        error("取子夹名称需要选择夹");
    return text(tabs->tabText(index));
}
i32 e_widget(const char *target, i32 op, i32 x, i32 y, i32 width, i32 height, Object *title) {
    auto name = QString::fromUtf8(target);
    auto obj = ui.get(name);
    auto w = qobject_cast<QWidget *>(obj);
    if (op == 0) {
        if (auto shell = dynamic_cast<Window *>(w)) {
            if (x == INT_MIN || x == 0)
                QTimer::singleShot(0, shell, [shell] { shell->close(); });
            else
                shell->close();
        } else {
            if (w) {
                // Child widgets owned by a group or tab die with their parent.
                // Remove their addresses before Qt drains deferred deletions.
                for (auto &child : ui.order.value(name.section('.', 0, 0)))
                    if (auto view = qobject_cast<QWidget *>(ui.items.value(child));
                        view && w->isAncestorOf(view))
                        ui.forget(child);
            }
            ui.forget(name);
            if (w)
                w->hide();
            if (auto t = qobject_cast<QTimer *>(obj))
                t->stop();
            obj->deleteLater();
        }
        return 0;
    }
    if (!w)
        error("该命令需要可视组件 " + name);
    auto shell = dynamic_cast<Window *>(w);
    auto body = shell ? shell->client() : w;
    switch (op) {
        case 1:
            w->setFocus();
            break;
        case 2:
            return w->hasFocus();
        case 3:
            return body->contentsRect().width();
        case 4:
            return body->contentsRect().height();
        case 5:
            w->setUpdatesEnabled(false);
            break;
        case 6:
            w->setUpdatesEnabled(true);
            break;
        case 7:
            w->update();
            break;
        case 8:
            w->update(x, y, width, height);
            break;
        case 9:
            QCoreApplication::removePostedEvents(w, QEvent::UpdateRequest);
            break;
        case 10:
            w->repaint();
            break;
        case 11:
            if (x != INT_MIN || y != INT_MIN)
                w->move(x == INT_MIN ? w->x() : x, y == INT_MIN ? w->y() : y);
            if (width != INT_MIN || height != INT_MIN)
                w->resize(width == INT_MIN ? w->width() : qBound(0, width, 16384),
                          height == INT_MIN ? w->height() : qBound(0, height, 16384));
            break;
        case 12:
            if (x == 2)
                w->lower();
            else
                w->raise();
            break;
        case 13:
            w->show();
            w->raise();
            w->activateWindow();
            break;
        case 14:
        case 16: {
            auto tabs = qobject_cast<QTabWidget *>(w);
            if (!tabs)
                error("此命令需要选择夹");
            if (op == 14)
                return tabs->count();
            if (x < 0 || x >= tabs->count())
                return 0;
            tabs->setTabText(x, str(title));
            return 1;
        }
    }
    return 0;
}
i32 e_list(const char *name, i32 op, i32 index, Object *value, i32 number) {
    return listCommand(ui.get(QString::fromUtf8(name)), op, index, str(value), number).toInt();
}
Object *e_list_text(const char *name, i32 index) {
    return text(listCommand(ui.get(QString::fromUtf8(name)), 239, index, {}, 0).toString());
}
static Object *rowIndices(const QVariantList &rows) {
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        array->data[i].value = rows.at(i).toInt();
    return array;
}
Object *e_list_selection(const char *name) {
    return rowIndices(listCommand(ui.get(QString::fromUtf8(name)), 254, 0, {}, 0).toList());
}
ComponentValue *e_box(const void *slot, i32 type) {
    auto result = new ComponentValue(typedValue(slot, type));
    if (slot && type == e::ir::Date)
        result->originalDate = loadValue<double>(slot);
    if (slot && type == e::ir::Text)
        if (auto value = loadValue<Text *>(slot))
            result->originalText = value->original;
    return result;
}
Array *e_box_array(const Array *source, i32 type) {
    auto result = new Array(true);
    if (!source) {
        result->dims = {0};
        return result;
    }
    result->dims = source->dims;
    result->data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        result->data[i].object = e_box(&source->data[i], type);
    return result;
}
Array *e_box_object_array(const Array *source, i32 type, i32 id) {
    auto result = new Array(true);
    if (!source) {
        result->dims = {0};
        return result;
    }
    result->dims = source->dims;
    result->data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        result->data[i].object = new BoxedObject(source->data[i].object, type, id);
    return result;
}
void e_append_values(Array *dest, const void *slot, i32 tag) {
    // Materialize each argument before evaluating the next. The caller may
    // reuse or resize the same input array in a subsequent expression.
    const auto array = tag >= 256 ? loadValue<const Array *>(slot) : nullptr;
    auto kind = tag >= 256 ? tag - 256 : tag;
    size_t count = array ? array->data.size() : size_t(tag < 256);
    auto start = dest->data.size();
    if (start + count > 32000000)
        error("通用型数组成员数超出范围");
    dest->data.resize(start + count);
    for (size_t i = 0; i < count; ++i) {
        const void *item = array ? &array->data[i] : slot;
        dest->data[start + i].object =
            kind == e::ir::Dynamic ? retain(loadValue<Object *>(item)) : e_box(item, kind);
    }
    dest->dims[0] = i32(dest->data.size());
}
i32 e_value_kind(const ComponentValue *value) {
    return value ? value->kind() : e::ir::Void;
}
ComponentValue *e_box_object(Object *object, i32 type, i32 id) {
    return new BoxedObject(object, type, id);
}
i32 e_box_object_type(const ComponentValue *value) {
    auto box = dynamic_cast<const BoxedObject *>(value);
    return box ? box->typeId : 0;
}
Object *e_unbox_object(const ComponentValue *value, i32 type, i32 id) {
    return retain(boxedObject(value, type, id));
}
void e_object_writeback(const ComponentValue *value, Object **slot, i32 type, i32 id) {
    auto next = boxedObject(value, type, id);
    if (*slot == next)
        return;
    auto copy = copyObject(next);
    release(*slot);
    *slot = copy;
}
ComponentValue *e_box_record(const Record *record, const char *layout) {
    if (!record || record->fields.size() != std::strlen(layout))
        error("组件参数的记录格式不匹配");
    QVariantList fields;
    for (size_t i = 0; i < record->fields.size(); ++i)
        fields << readValue(&record->fields[i], layout[i]);
    return new ComponentValue(fields);
}
void e_unbox_record(const ComponentValue *value, Record *record, const char *layout) {
    const auto fields = value ? value->value.toList() : QVariantList{};
    if (!record || record->fields.size() != std::strlen(layout) ||
        size_t(fields.size()) != record->fields.size())
        error("组件返回的记录格式不匹配");
    for (int i = 0; i < fields.size(); ++i)
        if (!writeValue(&record->fields[size_t(i)], layout[i], fields.at(i)))
            error("组件返回的记录字段类型不符");
}
void e_unbox(const ComponentValue *value, void *slot, i32 type) {
    if (value && value->kind() >= e::ir::Native)
        error("通用型中的对象不能转换为基本类型");
    if (value && type == e::ir::Text && (value->kind() == e::ir::Binary || !value->originalText.isNull())) {
        auto old = loadValue<Object *>(slot);
        storeValue(slot, value->kind() == e::ir::Binary ? binaryAsText(value->value.toByteArray())
                                                        : fromAnsi(value->originalText));
        release(old);
        return;
    }
    if (value && value->originalDate && (type == e::ir::Date || type == e::ir::Real)) {
        storeValue(slot, *value->originalDate);
        return;
    }
    if (!writeValue(slot, type, value ? value->value : QVariant{}))
        error("通用型数据无法转换");
}
void e_unbox_array(const Array *source, Array *dest, i32 type) {
    if (!dest || !source || !source->managed || dest->managed != e::ir::managed(e::ir::T(type)))
        error("通用型数组无法写回");
    // Build the converted storage first. Keep the destination array object
    // itself so other references observe both resizing and member updates.
    Array converted(dest->managed);
    converted.dims = source->dims;
    converted.data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i)
        e_unbox(static_cast<const ComponentValue *>(source->data[i].object), &converted.data[i], type);
    dest->data.swap(converted.data);
    dest->dims.swap(converted.dims);
}
void e_unbox_object_array(const Array *source, Array *dest, i32 type, i32 id) {
    if (!source || !dest || !source->managed || !dest->managed)
        error("通用型对象数组无法写回");
    // Resizing a generic array creates empty slots. Materialize these with
    // the original array's constructor, and preserve unchanged identities.
    Array converted(true);
    converted.dims = source->dims;
    converted.data.resize(source->data.size());
    for (size_t i = 0; i < source->data.size(); ++i) {
        auto boxed = static_cast<const ComponentValue *>(source->data[i].object);
        auto &item = converted.data[i].object;
        if (!boxed)
            item = dest->make ? dest->make() : nullptr;
        else {
            auto next = boxedObject(boxed, type, id);
            item = i < dest->data.size() && dest->data[i].object == next ? retain(next) : copyObject(next);
        }
    }
    dest->data.swap(converted.data);
    dest->dims.swap(converted.dims);
}
static QVariant callItem(const char *target, i32 op, const char *tags, const i32 *numbers,
                         Object *const *refs) {
    QVariantList args;
    for (int i = 0; tags[i]; ++i) {
        switch (tags[i]) {
            case '_':
            case 'R':
            case '-':
                args << QVariant{};
                break;
            case 'i':
                args << numbers[i];
                break;
            case 't':
                args << typedValue(refs[i], numbers[i]);
                break;
            case 'o':
                if (!dynamic_cast<NativeObject *>(refs[i]))
                    error("组件方法需要支持库对象");
                Q_FALLTHROUGH();
            case 'r':
                args << QVariant::fromValue(static_cast<void *>(refs[i]));
                break;
            case 'B': {
                auto array = dynamic_cast<Array *>(refs[i]);
                if (!array || array->managed || array->dims.size() != 1)
                    error("组件方法需要一维字节型数组");
                QByteArray data(int(array->data.size()), Qt::Uninitialized);
                for (int n = 0; n < data.size(); ++n)
                    data[n] = char(array->data[size_t(n)].value);
                args << data;
                break;
            }
            case 'v':
                args << (refs[i] ? static_cast<ComponentValue *>(refs[i])->value : QVariant{});
                break;
            case 's':
                args << str(refs[i]);
                break;
            case 'f':
                args << encodeFont(refs[i]);
                break;
            case 'b':
                args << bytes(refs[i]);
                break;
            case 'w':
                args << QVariant::fromValue(
                    ui.get(QString::fromUtf8(reinterpret_cast<const char *>(refs[i]))));
                break;
            case 'W':
            case 'a': {
                auto a = dynamic_cast<Array *>(refs[i]);
                if (!a || a->dims.size() != 1)
                    error("组件方法需要一维数组");
                QVariantList values;
                values.reserve(int(a->data.size()));
                for (auto &item : a->data) {
                    if (tags[i] == 'W') {
                        auto path = loadValue<const char *>(&item);
                        values << QVariant::fromValue(path ? ui.get(QString::fromUtf8(path)) : nullptr);
                    } else if (a->managed)
                        values << str(item.object);
                    else
                        values << i32(item.value);
                }
                if (tags[i] == 'W')
                    args += values;
                else
                    args << QVariant(values);
                break;
            }
        }
    }
    auto obj = ui.get(QString::fromUtf8(target));
    if (auto api = extension(obj))
        if (auto result = api->command(obj, op, args)) {
            if (!std::strpbrk(tags, "R_"))
                return *result;
            // Output slots follow the success flag in declaration order, including
            // omitted optional variables. Failed calls leave all variables intact.
            const auto values = result->toList();
            if (values.isEmpty())
                error("组件方法未返回参考参数");
            if (!values.first().toBool())
                return false;
            int outputs = 0;
            for (int i = 0; tags[i]; ++i)
                if (tags[i] == 'R' || tags[i] == '_')
                    ++outputs;
            if (values.size() != outputs + 1)
                error("组件方法返回的参考参数数量不符");
            for (int i = 0, n = 0; tags[i]; ++i) {
                if (tags[i] == 'R' || tags[i] == '_')
                    ++n;
                if (tags[i] == 'R' && !writeValue(refs[i], numbers[i], values.at(n)))
                    error("组件方法返回的参考参数类型不符");
            }
            return true;
        }
    if (auto printer = dynamic_cast<Printer *>(obj))
        return printer->invoke(op, args);
    if (auto canvas = dynamic_cast<Canvas *>(obj))
        return canvas->invoke(op, args);
    if (auto result = animationCommand(obj, op, args))
        return *result;
    return itemCommand(obj, op, args);
}
i32 e_item_number(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return callItem(target, op, tags, numbers, refs).toInt();
}
Object *e_item_object(const char *target, i32 op, const char *tags, const i32 *numbers,
                      Object *const *refs) {
    auto value = callItem(target, op, tags, numbers, refs);
    if (value.type() == QVariant::ByteArray)
        return new Text(value.toByteArray());
    return text(value.toString());
}
Object *e_item_indices(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    return rowIndices(callItem(target, op, tags, numbers, refs).toList());
}
const char *e_event_menu(const QVariantList *arguments, i32 index) {
    auto path = arguments ? arguments->value(index).toString() : QString{};
    if (!qobject_cast<QAction *>(ui.items.value(path)))
        error("菜单事件缺少有效菜单项");
    return ui.dispatch.identity(path);
}
Object *e_item_menus(const char *target, i32 op, const char *tags, const i32 *numbers,
                     Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toStringList();
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i) {
        auto path = rows.at(i);
        if (!qobject_cast<QAction *>(ui.items.value(path)))
            error("无法识别子菜单 " + path);
        storeValue(&array->data[i], ui.dispatch.identity(path));
    }
    return array;
}
Object *e_item_strings(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toStringList();
    auto array = new Array(true);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        array->data[i].object = text(rows.at(i));
    return array;
}
double e_item_real(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return callItem(target, op, tags, numbers, refs).toDouble();
}
Object *e_item_reals(const char *target, i32 op, const char *tags, const i32 *numbers,
                     Object *const *refs) {
    const auto rows = callItem(target, op, tags, numbers, refs).toList();
    auto array = new Array(false);
    array->dims.push_back(rows.size());
    array->data.resize(size_t(rows.size()));
    for (int i = 0; i < rows.size(); ++i)
        storeValue(&array->data[i], rows.at(i).toDouble());
    return array;
}
Object *e_item_font(const char *target, i32 op, const char *tags, const i32 *numbers, Object *const *refs) {
    return decodeFont(callItem(target, op, tags, numbers, refs).toByteArray());
}
Object *e_item_native(const char *target, i32 op, const char *tags, const i32 *numbers,
                      Object *const *refs) {
    // The statically compiled factory transfers one owned reference.
    auto value = callItem(target, op, tags, numbers, refs);
    if (value.userType() != QMetaType::VoidStar || !value.value<void *>())
        error("组件方法未返回对象");
    return static_cast<Object *>(value.value<void *>());
}
Object *e_item_variant(const char *target, i32 op, const char *tags, const i32 *numbers,
                       Object *const *refs) {
    return new ComponentValue(callItem(target, op, tags, numbers, refs));
}
Object *e_status_cmd(const char *target, i32 op, i32 index, Object *value, i32 width, Object *tip, i32 icon,
                     i32 style) {
    return text(statusCommand(ui.get(QString::fromUtf8(target)), op, index, str(value), width, str(tip),
                              icon, style));
}
i32 e_calendar_cmd(const char *target, i32 command, i32 year, i32 month, i32 day, i32 extra) {
    return changeDate(ui.get(QString::fromUtf8(target)), command, year, month, day, extra);
}
void e_command(const char *target, const char *cmd, Object *arg) {
    auto obj = ui.get(QString::fromUtf8(target));
    auto name = QString::fromUtf8(cmd);
    if (name == "销毁" || name == "关闭") {
        if (auto w = qobject_cast<QWidget *>(obj))
            return void(w->close());
    }
    if (name == "获取焦点")
        if (auto w = qobject_cast<QWidget *>(obj))
            return w->setFocus();
    if (name == "刷新显示")
        if (auto w = qobject_cast<QWidget *>(obj))
            return w->repaint();
    if (name == "调整层次")
        if (auto w = qobject_cast<QWidget *>(obj))
            return str(arg).toInt() == 2 ? w->lower() : w->raise();
    if (name == "加入文本" && appendEditBox(obj, str(arg)))
        return;
    if (auto edit = qobject_cast<QPlainTextEdit *>(obj)) {
        if (name == "滚动写行" || name == "写文本行")
            return edit->appendPlainText(str(arg));
        if (name == "清除")
            return edit->clear();
        if (name == "加入文本" || name == "写出" || name == "滚动写出")
            return edit->insertPlainText(str(arg));
    }
    if (auto edit = qobject_cast<QLineEdit *>(obj)) {
        if (name == "加入文本")
            return edit->setText(edit->text() + str(arg));
        if (name == "清除")
            return edit->clear();
    }
    if (auto x = qobject_cast<QComboBox *>(obj)) {
        if (name == "加入项目")
            return x->addItem(str(arg));
        if (name == "清空")
            return x->clear();
    }
    if (auto x = qobject_cast<QListWidget *>(obj)) {
        if (name == "加入项目")
            return x->addItem(str(arg));
        if (name == "清空")
            return x->clear();
    }
    error("未实现的组件方法 " + name);
}
Object *e_input(Object *hint, Object *title, Object *initial, i32 mode) {
    if (!ui.app)
        return nullptr;
    if (ui.options.contains("--ecc-test")) {
        for (const auto &s : ui.options)
            if (s.startsWith("--input="))
                return text(s.mid(8));
        return nullptr;
    }
    QInputDialog d(ui.forms.value(ui.start));
    d.setWindowTitle(str(title));
    d.setLabelText(str(hint));
    d.setOkButtonText("确认输入");
    d.setCancelButtonText("取消");
    if (mode == 2) {
        d.setIntRange(INT_MIN, INT_MAX);
        d.setIntValue(str(initial).toInt());
    } else if (mode == 3) {
        d.setDoubleRange(-1.e30, 1.e30);
        d.setDoubleDecimals(8);
        d.setDoubleValue(str(initial).toDouble());
    } else {
        d.setTextValue(str(initial));
        if (mode == 4)
            d.setTextEchoMode(QLineEdit::Password);
    }
    if (!d.exec())
        return nullptr;
    if (mode == 2)
        return text(QString::number(d.intValue()));
    if (mode == 3)
        return text(QString::number(d.doubleValue(), 'g', 15));
    return text(d.textValue());
}
i32 e_message(Object *message, i32 buttons, Object *title) {
    if (!ui.app || ui.options.contains("--ecc-test")) {
        e_print(message, 1);
        return 1;
    }
    auto buttonsMask = (buttons & 15) == 1   ? QMessageBox::Ok | QMessageBox::Cancel
                       : (buttons & 15) == 4 ? QMessageBox::Yes | QMessageBox::No
                                             : QMessageBox::Ok;
    auto result = QMessageBox::information(ui.forms.value(ui.start), str(title), str(message), buttonsMask);
    return result == QMessageBox::Ok       ? 1
           : result == QMessageBox::Cancel ? 2
           : result == QMessageBox::Yes    ? 6
                                           : 7;
}
i32 e_ui_run() {
    struct Cleanup {
        ~Cleanup() { ui.finish(); }
    } cleanup;
    if (ui.start.isEmpty())
        return 0;
    if (!ui.started)
        e_load_window(ui.start.toUtf8().constData(), nullptr, 0);
    if (ui.options.contains("--ecc-test")) {
        for (auto &arg : ui.options) {
            auto target = arg.section('=', 1, 1);
            if (!ui.designs.contains(target.section(',', 0, 0).section('.', 0, 0)))
                target = ui.start + "." + target;
            if (arg.startsWith("--exists=")) {
                std::puts(ui.items.contains(target) ? "真" : "假");
                continue;
            }
            if (arg.startsWith("--menu=")) {
                auto menu = qobject_cast<QAction *>(ui.get(target));
                if (!menu)
                    error("不是菜单项 " + target);
                if (menu->isEnabled())
                    menu->trigger();
            } else if (arg.startsWith("--click=")) {
                auto b = qobject_cast<QAbstractButton *>(ui.get(target));
                if (!b)
                    error("无法单击 " + target);
                b->click();
            } else if (arg.startsWith("--tool=")) {
                auto toolbar = qobject_cast<QToolBar *>(ui.get(target.section(',', 0, 0)));
                auto action =
                    toolbar ? toolbar->actions().value(target.section(',', 1, 1).toInt()) : nullptr;
                if (!action)
                    error("工具条按钮索引超出范围");
                if (action->isEnabled() && action->isVisible())
                    action->trigger();
            } else if (arg.startsWith("--mouse=")) {
                auto w = qobject_cast<QWidget *>(ui.get(target.section(',', 0, 0)));
                if (!w)
                    error("非窗口组件不能接收鼠标事件");
                QPointF pos(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                QMouseEvent down(QEvent::MouseButtonPress, pos, Qt::LeftButton, Qt::LeftButton,
                                 Qt::NoModifier);
                QMouseEvent up(QEvent::MouseButtonRelease, pos, Qt::LeftButton, Qt::NoButton,
                               Qt::NoModifier);
                QCoreApplication::sendEvent(w, &down);
                QCoreApplication::sendEvent(w, &up);
            } else if (arg.startsWith("--pixel=")) {
                auto obj = ui.get(target.section(',', 0, 0));
                auto canvas = dynamic_cast<Canvas *>(obj);
                auto pixels = canvas ? canvas->image() : animationPixels(obj);
                if (pixels.isNull())
                    if (auto widget = qobject_cast<QWidget *>(obj))
                        pixels = widget->grab().toImage();
                QPoint point(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                if (!pixels.rect().contains(point))
                    error("画板坐标无效");
                std::printf("%d\n", colorValue(pixels.pixelColor(point)));
            } else if (arg.startsWith("--mask=")) {
                auto obj = qobject_cast<QWidget *>(ui.get(target.section(',', 0, 0)));
                QPoint p(target.section(',', 1, 1).toInt(), target.section(',', 2, 2).toInt());
                if (!obj)
                    error("需要可视组件");
                auto mask = obj->window()->mask();
                std::puts((mask.isEmpty() ? obj->window()->rect().contains(p) : mask.contains(p)) ? "真"
                                                                                                  : "假");
            } else if (arg.startsWith("--tick=")) {
                advanceAnimation(ui.get(target.section(',', 0, 0)), target.section(',', 1, 1).toInt());
            } else if (arg.startsWith("--item=")) {
                auto object = ui.get(target.section(',', 0, 0));
                auto view = qobject_cast<QAbstractItemView *>(object);
                auto combo = qobject_cast<QComboBox *>(object);
                auto model = combo ? combo->model() : view ? view->model() : nullptr;
                if (!model)
                    error("读取表项需要列表或组合框");
                bool ok = false;
                auto row = target.section(',', 1, 1).toInt(&ok);
                if (!ok)
                    error("请指定表项索引");
                auto col = target.count(',') >= 2 ? target.section(',', 2, 2).toInt(&ok) : 0;
                auto index = model->index(row, col);
                if (!ok || !index.isValid())
                    error("表项或列索引越界");
                std::puts(index.data().toString().toUtf8().constData());
            } else if (arg.startsWith("--read=")) {
                auto s = ui.read(target.section('.', 0, -2), target.section('.', -1));
                std::puts(s.toUtf8().constData());
            } else if (arg.startsWith("--set=")) {
                ui.write(target.section('.', 0, -2), target.section('.', -1), arg.section('=', 2));
            }
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        }
        return 0;
    }
    return ui.forms.isEmpty() ? 0 : ui.app->exec();
}
} // extern "C"

int e::rt::projectControlHandle(QObject *object) {
    return object && !ui.items.key(object).isEmpty() ? controlHandle(object) : 0;
}
QWidget *e::rt::projectWidget(int handle) {
    if (!ui.app || ui.app->thread() != QThread::currentThread() || handle <= 0)
        return nullptr;
    auto w = qobject_cast<QWidget *>(controlFromHandle(handle));
    return w && projectControlHandle(w) == handle ? w : nullptr;
}
int e::rt::controlFeedback(int handle, int first, int second) {
    auto object = controlFromHandle(handle);
    if (!object)
        return 0;
    auto name = ui.items.key(object);
    if (name.isEmpty())
        return 0;
    return e_feedback(name.toUtf8().constData(), first, second, 1);
}

namespace {
void changeMode(const QString &name, QWidget *old, bool multiline) {
    auto w = changeEditMode(old, multiline);
    if (old == w)
        return;
    bool visible = !old->isHidden(), focused = old->hasFocus();
    ui.items[name] = w;
    ui.events.remove(old);
    ui.dispatch.forget(name, false);
    ui.dispatch.attach(name, bindEvent);
    old->blockSignals(true);
    old->hide();
    old->deleteLater();
    w->setVisible(visible);
    if (focused)
        w->setFocus();
}
} // namespace
