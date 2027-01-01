#include "classic.hpp"
#include "wire.hpp"

// The UI lives in a static library. Keep the resource registration in a
// global-scope function so the linker also pulls in Qt's resource object.
static QStringList screenFamilies() {
    Q_INIT_RESOURCE(classic_fonts);
    int id = QFontDatabase::addApplicationFont(":/fonts/ECCScreen12.ttf");
    return id < 0 ? QStringList{} : QFontDatabase::applicationFontFamilies(id);
}

namespace e::ide {
using namespace wire;
namespace {
class Resources {
    Bytes b;
    int base = 0;
    QVector<QPair<Id, QPair<Id, Id>>> segments;
    Id read(qint64 i) const {
        if (i < 0 || i > b.size() - 4)
            fail("位图资源越界");
        return qFromLittleEndian<Id>(b.constData() + i);
    }
    int locate(Id rva) const {
        for (auto &s : segments)
            if (rva >= s.first && rva - s.first < s.second.first) {
                auto pos = quint64(s.second.second) + rva - s.first;
                if (pos < quint64(b.size()))
                    return int(pos);
            }
        fail("位图地址无效");
    }
    QMap<int, Id> children(Id offset) const {
        QMap<int, Id> out;
        qint64 pos = base + qint64(offset & 0x7fffffff);
        auto n = read(pos + 12);
        int count = int((n & 65535) + (n >> 16));
        require(count < 4096, "资源过多");
        for (int i = 0; i < count; ++i)
            out[int(read(pos + 16 + 8 * i))] = read(pos + 20 + 8 * i);
        return out;
    }

public:
    explicit Resources(Bytes bytes) : b(std::move(bytes)) {
        qint64 pe = read(60);
        require(read(pe) == 0x4550 && (read(pe + 24) & 65535) == 0x10b, "无效 PE32 文件");
        int count = read(pe + 4) >> 16;
        require(count <= 128, "PE 节表异常");
        auto off = pe + 24 + (read(pe + 20) & 65535);
        for (int i = 0; i < count; ++i, off += 40)
            segments.append({read(off + 12), {read(off + 16), read(off + 20)}});
        base = locate(read(pe + 136));
    }
    QMap<int, QPixmap> load() {
        QMap<int, QPixmap> bitmaps;
        auto types = children(0);
        if (!types.contains(2))
            return {};
        auto entries = children(types[2]);
        for (auto it = entries.cbegin(); it != entries.cend(); ++it) {
            auto languages = children(it.value());
            if (languages.isEmpty())
                continue;
            qint64 data = base + qint64(languages.first());
            auto at = locate(read(data));
            auto len = read(data + 4);
            if (len < 40 || len > 1024 * 1024 || len > Id(b.size() - at))
                continue;
            int depth = int(read(at + 12) >> 16);
            if (depth > 32 || read(at) != 40 || read(at + 4) > 1024 || read(at + 8) > 256)
                continue;
            int colors = depth <= 8 ? 1 << depth : 0;
            if (read(at + 32))
                colors = int(read(at + 32));
            if (colors > 256 || colors < 0)
                continue;
            auto bmp = "BM" + dword(len + 14) + dword(0) + dword(54 + colors * 4) + b.mid(at, len);
            QImage image = QImage::fromData(bmp, "BMP").convertToFormat(QImage::Format_ARGB32);
            if (image.isNull())
                continue;
            QRgb bg = image.pixel(0, 0);
            if (bg == qRgb(192, 192, 192) || bg == qRgb(255, 0, 255) || bg == qRgb(212, 208, 200))
                for (int y = 0; y < image.height(); ++y)
                    for (int x = 0; x < image.width(); ++x)
                        if (image.pixel(x, y) == bg)
                            image.setPixel(x, y, 0);
            bitmaps[it.key()] = QPixmap::fromImage(image);
        }
        return bitmaps;
    }
};
} // namespace
QMap<int, QPixmap> Art::bitmapTable(const Str &path) {
    try {
        return Resources(readFile(path)).load();
    } catch (const Error &) {
        return {};
    }
}
Art::Art() {
    auto folder = libraryPath();
    if (!folder.isEmpty()) {
        ide = bitmapTable(folder + "/../e.exe");
        core = bitmapTable(folder + "/krnln.fne");
        const auto install = [&](const Str &name, const QMap<Str, int> &ids) {
            auto images = bitmapTable(folder + "/" + name + ".fne");
            for (auto it = ids.cbegin(); it != ids.cend(); ++it)
                if (images.contains(it.value()))
                    extensions[it.key()] = images.value(it.value());
        };
        install("iext", {{"树型框", 1131},
                         {"状态条", 2000},
                         {"工具条", 2018},
                         {"超级列表框", 2019},
                         {"透明标签", 1132}});
        install("iext2", {{"超级按钮", 11018},
                          {"高级影像框", 11017},
                          {"分隔条", 11016},
                          {"超级编辑框", 11015},
                          {"IP编辑框", 11014},
                          {"动画框", 11012},
                          {"动画物体", 11013}});
        install("iext3", {{"卷帘式菜单", 300}, {"高级选择夹", 303}});
        install("CnCalendar", {{"农历日期框", 102}, {"农历月历", 105}});
    }
}
const Art &art() {
    static Art cache;
    return cache;
}
QIcon Art::strip(int id, int ix, int width) const {
    auto pix = ide.value(id);
    if (ix < 0 || pix.width() < (ix + 1) * width)
        return {};
    return QIcon(pix.copy(ix * width, 0, width, pix.height()));
}
QIcon Art::completion(const Symbol &s) const {
    auto &kind = s.category;
    int id = 1;
    if (kind == "组件")
        id = 5;
    else if (kind == "窗口")
        id = 4;
    else if (kind == "属性" || kind == "成员" || kind == "COM 成员")
        id = 7;
    else if (kind == "命令" || kind == "流程控制")
        id = s.owner.isEmpty() ? 11 : 12;
    else if (kind == "子程序")
        id = s.owner.isEmpty() ? 0 : 12;
    else if (s.callable)
        id = 16;
    else if (kind == "数据类型" || kind == "类")
        id = 17;
    else if (kind == "常量" || kind == "逻辑值" || kind == "枚举项")
        id = 10;
    else if (kind == "参数")
        id = 8;
    else if (kind == "全局变量" || kind == "程序集变量" || kind == "类变量")
        id = 3;
    else if (kind == "声明" || kind == "标志")
        id = 19;
    else if (kind.contains("支持库") || kind == "原版接口")
        id = 18;
    auto icon = strip(573, id, 12);
    if (!icon.isNull())
        return icon;
    // Standalone installations use a small, fixed palette and integer pixels.
    QPixmap pix(12, 12);
    pix.fill(Qt::transparent);
    QPainter p(&pix);
    auto navy = QColor(0, 0, 128), blue = QColor(0, 0, 255);
    if (id == 4 || id == 5) {
        p.fillRect(0, 0, 11, 10, navy);
        p.fillRect(1, 2, 9, 7, Qt::white);
        p.fillRect(8, 0, 2, 1, Qt::white);
        if (id == 5) {
            p.fillRect(1, 3, 11, 9, navy);
            p.fillRect(2, 5, 9, 6, Qt::white);
            p.fillRect(4, 6, 1, 3, blue);
            p.fillRect(6, 7, 1, 2, Qt::red);
            p.fillRect(8, 6, 1, 3, blue);
        }
    } else if (id == 7 || id >= 17 || id == 10) {
        auto page = [&](int x, int y, int width, int height, QColor paper) {
            p.setPen(Qt::black);
            p.setBrush(paper);
            p.drawRect(x, y, width - 1, height - 1);
            for (int line = y + 2; line < y + height - 1; line += 2)
                p.fillRect(x + 2, line, width - 4, 1, blue);
        };
        if (id == 10) {
            page(4, 0, 8, 7, Qt::yellow);
            page(0, 5, 8, 7, Qt::yellow);
        } else {
            page(0, 1, 10, 11, id == 17 ? Qt::yellow : id == 18 ? Qt::cyan : Qt::white);
            if (id == 7) {
                p.fillRect(4, 1, 8, 5, navy);
                p.fillRect(5, 2, 6, 3, Qt::cyan);
                p.fillRect(6, 3, 3, 1, blue);
            }
        }
    } else {
        if (s.callable) {
            p.drawLine(1, 3, 1, 10);
            p.drawLine(0, 8, 2, 8);
            p.drawPoint(1, 9);
        }
        int x = s.callable ? 7 : 6;
        auto tint = id == 11              ? Qt::magenta
                    : id == 12 || id == 8 ? Qt::cyan
                    : id == 1             ? Qt::green
                    : id == 16            ? Qt::gray
                                          : Qt::yellow;
        p.setBrush(tint);
        p.drawPolygon(QPolygon({{x, 0}, {x + 4, 4}, {x + 4, 7}, {x, 11}, {x - 4, 7}, {x - 4, 4}}));
        p.drawLine(x - 3, 5, x, 8);
        p.drawLine(x, 8, x + 3, 5);
        p.drawLine(x, 8, x, 10);
        p.setPen(Qt::white);
        p.drawPoint(x - 1, 3);
    }
    p.end();
    return QIcon(pix);
}
QIcon Art::widget(const Str &type) const {
    static const QMap<Str, int> table{
        {"编辑框", 261},      {"图片框", 264},      {"外形框", 1002},       {"画板", 1020},
        {"分组框", 263},      {"标签", 262},        {"按钮", 265},          {"选择框", 266},
        {"单选框", 267},      {"组合框", 268},      {"列表框", 269},        {"选择列表框", 1032},
        {"横向滚动条", 270},  {"纵向滚动条", 1021}, {"进度条", 1133},       {"滑块条", 1132},
        {"选择夹", 1004},     {"影像框", 1014},     {"日期框", 1017},       {"月历", 1018},
        {"驱动器框", 1005},   {"目录框", 1006},     {"文件框", 1130},       {"颜色选择器", 1025},
        {"超级链接框", 1024}, {"调节器", 1028},     {"通用对话框", 1027},   {"时钟", 1003},
        {"打印机", 1035},     {"数据报", 1080},     {"客户", 1081},         {"服务器", 1082},
        {"端口", 1083},       {"表格", 1022},       {"数据源", 1136},       {"图形按钮", 271},
        {"外部数据库", 272},  {"通用提供者", 1137}, {"数据库提供者", 1146}, {"外部数据提供者", 1147}};
    auto icon = table.value(type);
    if (type == "指针") {
        QPixmap ptr(24, 24);
        ptr.fill(Qt::transparent);
        QPainter painter(&ptr);
        painter.setBrush(Qt::black);
        painter.drawPolygon(QPolygon({QPoint(7, 3), QPoint(7, 18), QPoint(11, 14), QPoint(15, 21),
                                      QPoint(16, 20), QPoint(13, 13), QPoint(18, 13)}));
        return QIcon(ptr);
    }
    if (core.contains(icon))
        return QIcon(core[icon]);
    if (extensions.contains(type))
        return QIcon(extensions.value(type));
    QPixmap fallback(24, 24);
    fallback.fill(Qt::transparent);
    QPainter p(&fallback);
    p.setPen(Qt::black);
    p.drawRect(2, 4, 19, 15);
    p.drawText(fallback.rect(), Qt::AlignCenter, type.left(1));
    return QIcon(fallback);
}
Str display(const Str &path) {
    return QFileInfo(path).completeBaseName();
}

QFont sourceFont() {
    // The source editor and code previews keep Song's half-width Latin
    // metrics and the bearings of its Chinese quotation marks.
    static const auto font = [] {
        const auto installed = QFontDatabase().families();
        QStringList families;
        for (auto name : {"SimSun", "宋体", "NSimSun", "新宋体", "SimSong", "简宋", "Songti SC", "STSong",
                          "Noto Serif CJK SC", "Source Han Serif SC", "AR PL UMing CN",
                          "WenQuanYi Zen Hei Mono", "WenQuanYi Micro Hei", "Arial"})
            if (installed.contains(name))
                families << name;
        QFont f;
        if (!families.isEmpty())
            f.setFamilies(families);
        f.setPixelSize(12);
        // Resolve these explicitly. Otherwise QWidget inherits the pixel
        // font's no-antialiasing flag, which drops thin strokes in Song.
        f.setStyleStrategy(QFont::PreferDefault);
        f.setKerning(true);
        return f;
    }();
    return font;
}

void classicStyle(QApplication &app) {
    app.setStyle(QStyleFactory::create("Windows"));
    app.setAttribute(Qt::AA_DontShowIconsInMenus, false);
    QPalette palette;
    for (auto role : {QPalette::Window, QPalette::Button})
        palette.setColor(role, QColor("#efefef"));
    for (auto role : {QPalette::Text, QPalette::WindowText, QPalette::ButtonText}) {
        palette.setColor(role, Qt::black);
        palette.setColor(QPalette::Disabled, role, QColor("#858585"));
    }
    palette.setColor(QPalette::Highlight, QColor("#095db7"));
    palette.setColor(QPalette::HighlightedText, Qt::white);
    palette.setColor(QPalette::Base, Qt::white);
    palette.setColor(QPalette::Light, Qt::white);
    palette.setColor(QPalette::Midlight, QColor("#dadada"));
    palette.setColor(QPalette::Mid, QColor("#a0a0a0"));
    palette.setColor(QPalette::Dark, QColor("#808080"));
    palette.setColor(QPalette::Shadow, QColor("#383838"));
    app.setPalette(palette);
    auto screen = sourceFont();
    static const auto pixels = screenFamilies();
    if (!pixels.isEmpty()) {
        screen.setFamilies(pixels + screen.families());
        screen.setKerning(false);
        // The font is drawn on a 12×12 grid. Keep its edges on the same
        // logical pixels on Retina screens as on a 1× Windows desktop.
        if (qFuzzyCompare(app.devicePixelRatio(), qreal(qRound(app.devicePixelRatio()))))
            screen.setStyleStrategy(QFont::NoAntialias);
    }
    app.setFont(screen);
    QApplication::setWheelScrollLines(3);
}
} // namespace e::ide
