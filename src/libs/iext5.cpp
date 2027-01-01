#include "iext5.hpp"
#include "drawing.hpp"
#include "extensions.hpp"
#include "images.hpp"
#include "../rt.hpp"
#include <cmath>

namespace e::rt {
namespace {
QString decoded(QByteArray input) {
    if (input.endsWith('\0'))
        input.chop(1);
    if (input.startsWith("\xef\xbb\xbf"))
        return QString::fromUtf8(input.mid(3));
    auto utf8 = QString::fromUtf8(input);
    return utf8.toUtf8() == input ? utf8 : decode(input);
}

// Both version 1 controls store the variable-size icon and picture lists
// between the fixed fields and the trailing NUL-terminated HTML/CSS blobs.
QJsonObject legacy(const QJsonObject &config, bool tip) {
    auto bytes = QByteArray::fromBase64(config["原属性"].toString().toLatin1());
    auto word = [&](int pos) {
        return qFromLittleEndian<qint32>(bytes.constData() + pos);
    };
    int at = tip ? 80 : 52;
    if (bytes.size() < at || word(0) != 1)
        return config;
    QJsonObject saved;
    auto blob = [&](const QString &key) {
        if (bytes.size() - at < 4)
            return false;
        int size = word(at);
        at += 4;
        if (size < 0 || size > bytes.size() - at)
            return false;
        auto data = bytes.mid(at, size);
        if ((key == "超文本" || key == "层叠样式表") && data.endsWith('\0'))
            data.chop(1);
        saved[key] = QString::fromLatin1(data.toBase64());
        at += size;
        return true;
    };
    if (!blob("图标图片组") || !blob("图片图片组"))
        return config;
    saved[tip ? "背景颜色一" : "背景颜色"] = word(tip ? 20 : 24);
    saved["背景颜色二"] = word(tip ? 24 : 28);
    saved["背景颜色三"] = word(tip ? 28 : 32);
    saved["背景效果"] = word(tip ? 32 : 36);
    saved["透明度"] = word(tip ? 44 : 48);
    if (tip) {
        saved["粒度值"] = word(36);
        saved["手柄方位"] = word(40);
        for (auto key :
             {"圆角横向尺寸", "圆角纵向尺寸", "水平边距",       "垂直边距",       "手柄宽度",
              "手柄高度",     "手柄边距",     "手柄水平偏移量", "手柄垂直偏移量", "显示前延时",
              "自动停留时间", "淡入时间",     "淡出时间",       "边线颜色",       "水平边线宽度",
              "垂直边线宽度", "阴影是否渐变", "阴影灰度",       "阴影水平偏移量", "阴影垂直偏移量",
              "阴影水平深度", "阴影垂直深度"}) {
            if (bytes.size() - at < 4)
                return config;
            saved[key] = word(at);
            at += 4;
        }
    } else {
        saved["边框"] = word(16);
        if (bytes.size() - at < 12)
            return config;
        at += 12;
        if (!blob("超文本"))
            return config;
    }
    if (!blob("层叠样式表"))
        return config;
    for (auto it = config.begin(); it != config.end(); ++it)
        saved[it.key()] = it.value();
    return saved;
}

class Appearance {
public:
    QMap<QString, int> values{
        {"背景颜色二", 0xc0c0ff}, {"背景颜色三", 0xffc0c0}, {"背景效果", 0}, {"透明度", 0}};
    QMap<QString, bool> flags;
    QMap<QString, QByteArray> blobs;
    QMap<QString, EventHandler> events;
    QVector<QPixmap> icons, pictures;
    QString root;
    bool balloon;
    explicit Appearance(const QJsonObject &input, bool tip) : balloon(tip) {
        auto settings = legacy(input, tip);
        if (tip) {
            values.insert({{"背景颜色一", 0xe1ffff},
                           {"背景颜色(无用)", 0xe1ffff},
                           {"粒度值", 5},
                           {"手柄方位", 9},
                           {"圆角横向尺寸", 16},
                           {"圆角纵向尺寸", 16},
                           {"水平边距", 12},
                           {"垂直边距", 12},
                           {"手柄宽度", 12},
                           {"手柄高度", 16},
                           {"手柄边距", 16},
                           {"手柄水平偏移量", 0},
                           {"手柄垂直偏移量", 0},
                           {"显示前延时", 600},
                           {"自动停留时间", 3000},
                           {"淡入时间", 0},
                           {"淡出时间", 0},
                           {"边线颜色", 0},
                           {"水平边线宽度", 1},
                           {"垂直边线宽度", 1},
                           {"阴影灰度", 60},
                           {"阴影水平偏移量", 5},
                           {"阴影垂直偏移量", 3},
                           {"阴影水平深度", 7},
                           {"阴影垂直深度", 7}});
            flags = {{"带手柄", true},
                     {"阴影", true},
                     {"圆角", true},
                     {"文本垂直居中", false},
                     {"文本底对齐", false},
                     {"图标垂直居中", false},
                     {"图标底对齐", false},
                     {"窗口未激活时显示", false},
                     {"组件被禁止时显示", false},
                     {"可多次显示", false},
                     {"跟随鼠标", false},
                     {"鼠标离开时隐藏", true},
                     {"鼠标悬停时隐藏", false},
                     {"禁止自动隐藏", false},
                     {"阴影是否渐变", true}};
        } else {
            values["边框"] = 3;
            values["背景颜色"] = 0xe1ffff;
            root = settings["根路径"].toString();
        }
        for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
            auto key = it.key();
            if (flags.contains(key))
                flags[key] = it.value().toVariant().toBool();
            if (values.contains(key))
                put(key, QString::number(it.value().toInt()));
        }
        for (auto key : {"超文本", "层叠样式表", "图标图片组", "图片图片组"})
            if (settings.contains(key))
                putBytes(key, QByteArray::fromBase64(settings[key].toString().toLatin1()));
    }
    virtual ~Appearance() = default;
    virtual void changed() = 0;
    int notify(const QString &key, QVariantList &args) {
        auto fn = events.value(key);
        return fn ? fn(&args) : -1;
    }
    std::optional<QString> read(const QString &key) const {
        if (!balloon && key == "根路径")
            return root;
        if (flags.contains(key))
            return flags.value(key) ? "真" : "假";
        if (values.contains(key))
            return QString::number(values.value(key));
        return std::nullopt;
    }
    bool put(const QString &key, const QString &text) {
        if (!balloon && key == "根路径") {
            root = text;
            return true;
        }
        int value = text.toInt();
        if (flags.contains(key)) {
            flags[key] = text == "真" || value != 0;
            return true;
        }
        if (!values.contains(key))
            return false;
        if (key == "透明度" || key == "阴影灰度")
            value = qBound(0, value, 100);
        else if (key == "手柄方位")
            value = qBound(0, value, 11);
        else if (key == "边框")
            value = qBound(0, value, 5);
        else if (key == "背景效果")
            value = qBound(0, value, 15);
        else if (key.endsWith("偏移量"))
            value = qBound(-4096, value, 4096);
        else if (key.endsWith("时间") || key.endsWith("延时"))
            value = qMax(0, value);
        else if (!key.contains("颜色"))
            value = qBound(0, value, 4096);
        values[key] = value;
        return true;
    }
    bool binary(const QString &key) const {
        return key == "层叠样式表" || key == "图标图片组" || key == "图片图片组" ||
               (!balloon && key == "超文本");
    }
    bool putBytes(const QString &key, const QByteArray &data) {
        if (!binary(key))
            return false;
        blobs[key] = data;
        if (key == "图标图片组")
            icons = imageList(data);
        if (key == "图片图片组")
            pictures = imageList(data);
        return true;
    }
    QBrush background(QRectF area) const {
        auto a = rgbOf(values.value(balloon ? "背景颜色一" : "背景颜色"));
        auto b = rgbOf(values.value("背景颜色二")), c = rgbOf(values.value("背景颜色三"));
        int effect = values.value("背景效果");
        if (!effect)
            return a;
        bool horizontal = effect == 1 || effect == 3 || effect == 5 || effect == 9 || effect == 11;
        QLinearGradient gradient(area.topLeft(), horizontal ? area.topRight() : area.bottomLeft());
        gradient.setColorAt(0, a);
        gradient.setColorAt(1, b);
        if (effect == 3 || effect == 4 || effect == 5 || effect == 6) {
            gradient.setColorAt(.5, b);
            gradient.setColorAt(1, effect < 5 ? a : c);
        } else if (effect == 15) {
            gradient.setColorAt(.42, a.lighter(125));
            gradient.setColorAt(.48, b.darker(115));
            gradient.setColorAt(.52, c);
        } else if (effect >= 7) {
            int steps = qBound(2, 128 / qMax(1, values.value("粒度值", 5)), 128);
            for (int i = 1; i < steps; ++i) {
                double x = double(i) / steps;
                double t = effect == 7   ? ((i * 73) % 101) / 100.
                           : effect == 8 ? std::sqrt(x)
                           : effect < 11 ? x * x
                                         : .5 + (effect == 13   ? .1
                                                 : effect == 14 ? .49
                                                                : .3) *
                                                    std::sin(x * 25);
                auto mix = [&](int lo, int hi) {
                    return qRound(lo + (hi - lo) * t);
                };
                gradient.setColorAt(
                    x, QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue())));
            }
        }
        return gradient;
    }
};

using Attributes = QMap<QString, QString>;
Attributes attributes(QString raw) {
    raw.replace(QChar(0x201c), '"').replace(QChar(0x201d), '"');
    static const QRegularExpression field(
        R"re(([a-zA-Z][\w-]*)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?)re");
    Attributes fields;
    auto it = field.globalMatch(raw);
    while (it.hasNext()) {
        auto item = it.next();
        fields[item.captured(1).toLower()] = item.captured(2) + item.captured(3) + item.captured(4);
    }
    return fields;
}

QString safeCss(QString text) {
    // Rich text accepts a CSS subset, with no imports or external resources.
    if (text.contains('@') || text.contains('\\') || text.contains("url", Qt::CaseInsensitive) ||
        text.contains("/*") || text.contains('<') || text.contains('>'))
        return {};
    return text;
}

QImage localImage(const QString &root, QString name) {
    name.replace('\\', '/');
    auto folder = QDir::fromNativeSeparators(root);
    if (folder.isEmpty() || folder.startsWith("//") || folder.startsWith(':') || name.isEmpty() ||
        name.startsWith('/') || name.contains(':') || name.contains(QChar::Null))
        return {};
    auto base = QDir(folder).canonicalPath();
    if (base.isEmpty() || base.startsWith("//"))
        return {};
    auto path = base;
    for (const auto &part : name.split('/', Qt::SkipEmptyParts)) {
        if (part == ".." || part == ".")
            return {};
        path = QDir(path).filePath(part);
        if (QFileInfo(path).isSymLink())
            return {};
    }
    auto info = QFileInfo(path);
    if (!info.isFile() || info.size() > 32 * 1024 * 1024)
        return {};
    auto actual = info.canonicalFilePath();
    if (!actual.startsWith(base.endsWith('/') ? base : base + "/"))
        return {};
    QFile f(actual);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    auto data = f.read(32 * 1024 * 1024);
    if (!data.startsWith("\x89PNG\r\n\x1a\n") && !data.startsWith("BM") &&
        !data.startsWith("\xff\xd8\xff") && !data.startsWith("GIF87a") && !data.startsWith("GIF89a"))
        return {};
    return decodeImage(data);
}

QImage styledImage(QImage input, const QString &effects, const QColor &mask) {
    if (effects.isEmpty() && !mask.isValid())
        return input;
    auto data = input.convertToFormat(QImage::Format_ARGB32);
    bool gray = effects.contains('g'), light = effects.contains('l'), dark = effects.contains('d');
    for (int y = 0; y < data.height(); ++y) {
        auto row = reinterpret_cast<QRgb *>(data.scanLine(y));
        for (int x = 0; x < data.width(); ++x) {
            auto &pixel = row[x];
            if (mask.isValid() && (pixel & 0xffffff) == (mask.rgb() & 0xffffff)) {
                pixel = 0;
                continue;
            }
            auto adjust = [&](int n) {
                if (gray)
                    n = qGray(pixel);
                if (dark)
                    n = n * 2 / 3;
                if (light)
                    n = (n + 255) / 2;
                return n;
            };
            pixel = qRgba(adjust(qRed(pixel)), adjust(qGreen(pixel)), adjust(qBlue(pixel)), qAlpha(pixel));
        }
    }
    if (effects.contains('s')) {
        QImage shadow(data.size(), QImage::Format_ARGB32_Premultiplied);
        shadow.fill(Qt::transparent);
        QPainter p(&shadow);
        p.drawImage(2, 2, data);
        p.setCompositionMode(QPainter::CompositionMode_SourceIn);
        p.fillRect(shadow.rect(), QColor(0, 0, 0, 100));
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        p.drawImage(0, 0, data);
        p.end();
        return shadow;
    }
    return data;
}

// Only the image and anchor tokens generated below reach the text layout.
// The document never delegates a URI to a browser, a file loader or a network API.
class Document final : public QTextDocument {
    struct Image {
        QUrl id;
        QString link;
        QImage normal, hot;
    };
    QVector<Image> images;
    QMap<QString, QString> actions;
    QString active;
    qint64 pixels = 0;
    QVariant loadResource(int type, const QUrl &) override {
        if (type == ImageResource) {
            QImage empty(1, 1, QImage::Format_ARGB32);
            empty.fill(Qt::transparent);
            return empty;
        }
        return QByteArray("");
    }
    QString picture(const Appearance &style, const Attributes &fields, const QString &anchor) {
        if (images.size() >= 2048 || pixels >= 32000000)
            return {};
        QImage source;
        if (fields.contains("index")) {
            bool ok = false;
            int index = fields.value("index").toInt(&ok);
            if (ok)
                source = style.pictures.value(index).toImage();
        } else
            source = localImage(style.root, fields.value("src", fields.value("file")));
        if (source.isNull())
            return {};
        pixels += qint64(source.width()) * source.height();
        if (pixels > 32000000)
            return {};
        QColor mask;
        if (fields.contains("mask")) {
            mask = QColor(fields.value("mask"));
            if (!mask.isValid())
                mask = Qt::magenta;
        }
        auto normal = styledImage(source, fields.value("style").toLower(), mask);
        auto hot = fields.contains("hotstyle")
                       ? styledImage(source, fields.value("hotstyle").toLower(), mask)
                       : normal;
        auto token = "ecc-image:" + QString::number(images.size());
        QUrl id(token);
        addResource(ImageResource, id, normal);
        images.append({id, anchor, normal, hot});
        auto size = [&](const QString &key, int original) {
            auto field = fields.value(key);
            bool percent = field.endsWith('%');
            if (percent)
                field.chop(1);
            double n = field.toDouble();
            if (percent)
                n = n * original / 100.;
            return n > 0 ? qRound(qBound(1., n, 4096.)) : original;
        };
        return QString("<img src=\"%1\" width=\"%2\" height=\"%3\">")
            .arg(token)
            .arg(size("width", source.width()))
            .arg(size("height", source.height()));
    }
    QString markup(const QString &input, const Appearance &style) {
        static const QSet<QString> allowed{
            "html", "body", "div",    "p",      "span", "font", "a",         "b",   "strong", "em",
            "i",    "u",    "s",      "strike", "sub",  "sup",  "small",     "big", "br",     "hr",
            "pre",  "code", "center", "h1",     "h2",   "h3",   "h4",        "h5",  "h6",     "table",
            "tr",   "td",   "th",     "ul",     "ol",   "li",   "blockquote"};
        static const QRegularExpression tag(R"re(<\s*(/?)\s*([a-zA-Z][\w-]*)([^<>]*)>)re");
        auto tokens = tag.globalMatch(input);
        QString out, anchor, ignored;
        int cursor = 0, sequence = 0, tables = 0;
        auto appendText = [&](int end) {
            if (!ignored.isEmpty())
                return;
            auto raw = input.mid(cursor, end - cursor);
            raw.replace("<", "&lt;").replace("\r\n", "\n").replace('\r', '\n').replace("\n", "<br>");
            out += raw;
        };
        while (tokens.hasNext()) {
            auto token = tokens.next();
            appendText(token.capturedStart());
            cursor = token.capturedEnd();
            auto name = token.captured(2).toLower();
            bool end = !token.captured(1).isEmpty();
            if (!ignored.isEmpty()) {
                if (end && name == ignored)
                    ignored.clear();
                continue;
            }
            if (name == "script" || name == "style" || name == "iframe" || name == "object") {
                if (!end)
                    ignored = name;
                continue;
            }
            auto raw = token.captured(3);
            if (name == "br" || name == "t") {
                auto count = raw.remove(QRegularExpression("[^0-9]")).toInt();
                out += QString(name == "br" ? "<br>" : "&nbsp;&nbsp;&nbsp;&nbsp;")
                           .repeated(qBound(1, count, 128));
                continue;
            }
            auto fields = attributes(raw);
            if (name == "image" || name == "ilst" || name == "img") {
                if (!end)
                    out += picture(style, fields, anchor);
                continue;
            }
            if (name == "left" || name == "right") {
                fields["align"] = name;
                name = "div";
            }
            if (name == "baseline" || name == "middle" || name == "vcenter" || name == "bottom" ||
                name == "top") {
                fields["style"] = "vertical-align:" + (name == "vcenter" ? QString("middle") : name);
                name = "span";
            }
            if (!allowed.contains(name))
                continue;
            if (name == "table") {
                if (end) {
                    if (!tables || tables-- > 16)
                        continue;
                } else if (++tables > 16)
                    continue;
            }
            if (end) {
                if (name == "a")
                    anchor.clear();
                out += "</" + name + ">";
                continue;
            }
            out += "<" + name;
            if (name == "a") {
                anchor = "ecc-link:" + QString::number(++sequence);
                out += " href=\"" + anchor + "\"";
                if (fields.contains("event") || fields.contains("msg"))
                    actions[anchor] = fields.value("event", fields.value("msg"));
            }
            auto css = safeCss(fields.value("style"));
            if (name == "font") {
                if (!css.contains(':')) {
                    auto flags = css.toLower();
                    css.clear();
                    if (flags.contains('b'))
                        css += "font-weight:bold;";
                    if (flags.contains('i'))
                        css += "font-style:italic;";
                    if (flags.contains('u'))
                        css += "text-decoration:underline;";
                    if (flags.contains('s'))
                        css += "text-decoration:line-through;";
                }
                auto size = fields.take("size");
                if (!size.isEmpty())
                    css += ";font-size:" + size + (size.back().isDigit() ? "pt" : "");
                if (fields.contains("bkgnd"))
                    css += ";background-color:" + fields.value("bkgnd");
                if (fields.contains("weight"))
                    css += ";font-weight:" + fields.value("weight");
            }
            if (!css.isEmpty())
                out += " style=\"" + safeCss(css).toHtmlEscaped() + "\"";
            for (const auto key : {"color", "face", "align", "valign", "bgcolor", "bordercolor", "class"})
                if (fields.contains(key))
                    out += " " + QString(key) + "=\"" + fields.value(key).toHtmlEscaped() + "\"";
            for (const auto key : {"width", "height", "size", "border", "colspan", "rowspan", "cellpadding",
                                   "cellspacing"}) {
                if (!fields.contains(key))
                    continue;
                auto value = fields.value(key);
                bool percent = value.endsWith('%');
                if (percent)
                    value.chop(1);
                int n = qBound(0, value.toInt(), QString(key).endsWith("span") ? 64 : 4096);
                out += " " + QString(key) + "=\"" + QString::number(n) + (percent ? "%\"" : "\"");
            }
            out += ">";
        }
        appendText(input.size());
        return out;
    }

public:
    void setup(const Appearance &style, const QString &html, const QFont &font) {
        clear();
        active.clear();
        actions.clear();
        images.clear();
        pixels = 0;
        setDefaultFont(font);
        setDocumentMargin(0);
        setDefaultStyleSheet(safeCss(decoded(style.blobs.value("层叠样式表"))));
        setHtml("<body>" + markup(html, style) + "</body>");
    }
    QString linkAt(QPoint point) const { return documentLayout()->anchorAt(point); }
    QString action(const QString &link) const { return actions.value(link); }
    bool hover(const QString &link) {
        if (active == link)
            return false;
        for (const auto &image : images) {
            if (image.link.isEmpty() || (image.link != link && image.link != active))
                continue;
            addResource(ImageResource, image.id, image.link == link ? image.hot : image.normal);
        }
        active = link;
        markContentsDirty(0, characterCount());
        return true;
    }
};

class HtmlView final : public QAbstractScrollArea, public Appearance {
    Document doc;
    QString pressed;
    QPoint scroll() const { return {horizontalScrollBar()->value(), verticalScrollBar()->value()}; }
    void layoutText() {
        doc.setTextWidth(qMax(1, viewport()->width() - 8));
        auto size = doc.size().toSize() + QSize(8, 8);
        horizontalScrollBar()->setPageStep(viewport()->width());
        horizontalScrollBar()->setRange(0, qMax(0, size.width() - viewport()->width()));
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setRange(0, qMax(0, size.height() - viewport()->height()));
        viewport()->update();
    }
    QString linkAt(QPoint p) const { return doc.linkAt(p + scroll() - QPoint(4, 4)); }
    void changeEvent(QEvent *event) override {
        QAbstractScrollArea::changeEvent(event);
        if (event->type() == QEvent::FontChange)
            changed();
    }
    void resizeEvent(QResizeEvent *) override { layoutText(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(viewport());
        p.setOpacity((100 - values["透明度"]) / 100.);
        p.fillRect(viewport()->rect(), background(viewport()->rect()));
        p.translate(QPoint(4, 4) - scroll());
        doc.drawContents(&p, QRectF(scroll() - QPoint(4, 4), viewport()->size()));
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        auto link = linkAt(event->pos());
        viewport()->setCursor(link.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
        if (doc.hover(link))
            viewport()->update();
    }
    void leaveEvent(QEvent *) override {
        if (doc.hover({}))
            viewport()->update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        pressed = event->button() == Qt::LeftButton ? linkAt(event->pos()) : QString{};
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        auto link = linkAt(event->pos());
        bool match = event->button() == Qt::LeftButton && link == pressed;
        pressed.clear();
        if (match) {
            auto id = doc.action(link);
            if (!id.isNull()) {
                QVariantList args{id};
                notify("自定义超链接被单击", args);
            }
        }
    }

public:
    HtmlView(const QJsonObject &settings, QWidget *parent)
        : QAbstractScrollArea(parent), Appearance(settings, false) {
        viewport()->setAutoFillBackground(false);
        viewport()->setMouseTracking(true);
        changed();
    }
    void changed() override {
        static constexpr int styles[]{QFrame::NoFrame,
                                      QFrame::Panel | QFrame::Sunken,
                                      QFrame::Panel | QFrame::Raised,
                                      QFrame::StyledPanel | QFrame::Sunken,
                                      QFrame::Box | QFrame::Sunken,
                                      QFrame::Box | QFrame::Plain};
        setFrameStyle(styles[values["边框"]]);
        doc.setup(*this, decoded(blobs.value("超文本")), font());
        layoutText();
    }
};

class Popup final : public QWidget {
    Appearance &style;
    Document doc;
    QPixmap icon;
    QPainterPath shape;
    QRect body;
    QPoint tip, textAt, iconAt;
    QString down;
    QPropertyAnimation fade;
    int dim(const QString &key) const { return qBound(0, style.values.value(key), 512); }
    void drawShadow(QPainter &p) const {
        if (!style.flags.value("阴影"))
            return;
        auto dx = style.values.value("阴影水平偏移量"), dy = style.values.value("阴影垂直偏移量");
        int x = dim("阴影水平深度"), y = dim("阴影垂直深度");
        int steps = style.flags.value("阴影是否渐变") ? qBound(1, qMax(x, y), 32) : 1;
        int alpha = qRound(255 * style.values.value("阴影灰度") / 100. / steps);
        for (int i = 0; i < steps; ++i) {
            auto offset = QPoint(dx + i * x / steps, dy + i * y / steps);
            p.fillPath(shape.translated(offset), QColor(0, 0, 0, alpha));
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        drawShadow(p);
        p.fillPath(shape, style.background(body));
        int h = dim("水平边线宽度"), v = dim("垂直边线宽度");
        if (h || v) {
            auto color = rgbOf(style.values.value("边线颜色"));
            if (h == v)
                p.strokePath(shape, QPen(color, h));
            else {
                // Stroke the same outline in scaled coordinates to retain the
                // two independent line weights around the rounded corners.
                QTransform scale = QTransform::fromScale(qMax(1, v), qMax(1, h));
                p.save();
                p.setWorldTransform(scale, true);
                p.strokePath(scale.inverted().map(shape), QPen(color, 1));
                p.restore();
            }
        }
        if (!icon.isNull())
            p.drawPixmap(iconAt, icon);
        p.setClipRect(body);
        p.translate(textAt);
        doc.drawContents(&p);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        auto link = doc.linkAt(event->pos() - textAt);
        setCursor(link.isEmpty() ? Qt::ArrowCursor : Qt::PointingHandCursor);
        if (doc.hover(link))
            update();
    }
    void leaveEvent(QEvent *) override {
        if (doc.hover({}))
            update();
    }
    void mousePressEvent(QMouseEvent *event) override {
        down = event->button() == Qt::LeftButton ? doc.linkAt(event->pos() - textAt) : QString{};
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        auto link = doc.linkAt(event->pos() - textAt);
        auto id = event->button() == Qt::LeftButton && down == link ? doc.action(link) : QString{};
        down.clear();
        auto fn = clicked;
        if (fn)
            fn(id);
    }
    void animate(qreal to, int duration) {
        fade.stop();
        if (duration <= 0) {
            if (to > 0)
                setWindowOpacity(to);
            else
                hide();
            return;
        }
        fade.setDuration(duration);
        fade.setStartValue(windowOpacity());
        fade.setEndValue(to);
        fade.start();
    }

public:
    std::function<void(const QString &)> clicked;
    Popup(Appearance &config, QWidget *parent)
        : QWidget(parent, Qt::ToolTip | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint |
                              Qt::WindowDoesNotAcceptFocus),
          style(config), fade(this, "windowOpacity") {
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setMouseTracking(true);
        connect(&fade, &QPropertyAnimation::finished, this, [this] {
            if (fade.endValue().toReal() == 0)
                hide();
        });
    }
    void dismiss(bool immediately) { animate(0, immediately ? 0 : style.values.value("淡出时间")); }
    void place(QPoint point) {
        auto screen = QGuiApplication::screenAt(point);
        if (!screen)
            screen = QGuiApplication::primaryScreen();
        if (!screen)
            return;
        auto bounds = screen->availableGeometry();
        QPoint pos = point - tip +
                     QPoint(style.values.value("手柄水平偏移量"), style.values.value("手柄垂直偏移量"));
        pos.setX(qBound(bounds.left(), pos.x(), qMax(bounds.left(), bounds.right() - width() + 1)));
        pos.setY(qBound(bounds.top(), pos.y(), qMax(bounds.top(), bounds.bottom() - height() + 1)));
        move(pos);
    }
    void showAt(QPoint point, const QString &text, int iconIndex) {
        auto &flags = style.flags;
        doc.setup(style, text, font());
        doc.setTextWidth(600);
        doc.setTextWidth(qMin(600., doc.idealWidth() + 1));
        auto size = doc.size().toSize().boundedTo(QSize(2048, 2048));
        icon = style.icons.value(iconIndex);
        if (icon.width() > 512 || icon.height() > 512)
            icon = icon.scaled(512, 512, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        int mx = dim("水平边距"), my = dim("垂直边距");
        int extra = icon.isNull() ? 0 : icon.width() + 6;
        int h = qMax(size.height(), icon.height()), w = size.width() + extra;
        int orientation = style.values.value("手柄方位"), side = orientation / 3;
        int arrow = flags.value("带手柄") ? dim("手柄高度") : 0;
        int border = qMax(dim("水平边线宽度"), dim("垂直边线宽度")) / 2 + 1;
        int left = border + (side == 1 ? arrow : 0), top = border + (side == 0 ? arrow : 0);
        int right = border + (side == 2 ? arrow : 0), bottom = border + (side == 3 ? arrow : 0);
        if (flags.value("阴影")) {
            auto dx = style.values.value("阴影水平偏移量"), dy = style.values.value("阴影垂直偏移量");
            left += qMax(0, -dx);
            top += qMax(0, -dy);
            right += qMax(0, dx + dim("阴影水平深度"));
            bottom += qMax(0, dy + dim("阴影垂直深度"));
        }
        body = QRect(left, top, qMax(2, w + 2 * mx), qMax(2, h + 2 * my));
        resize(body.width() + left + right, body.height() + top + bottom);
        auto shift = [&](const QString &name, int height) {
            int room = h - height;
            return flags.value(name + "底对齐") ? room : flags.value(name + "垂直居中") ? room / 2 : 0;
        };
        textAt = body.topLeft() + QPoint(mx + extra, my + shift("文本", size.height()));
        iconAt = body.topLeft() + QPoint(mx, my + shift("图标", icon.height()));
        shape = QPainterPath();
        if (flags.value("圆角"))
            shape.addRoundedRect(body, dim("圆角横向尺寸") / 2., dim("圆角纵向尺寸") / 2.);
        else
            shape.addRect(body);
        bool horizontal = side == 0 || side == 3;
        int extent = horizontal ? body.width() : body.height();
        int half = qMin(dim("手柄宽度") / 2, extent / 2);
        int margin = qBound(half, dim("手柄边距"), extent / 2);
        int along = orientation % 3 == 0 ? margin : orientation % 3 == 1 ? extent / 2 : extent - margin;
        QPoint normal = horizontal ? QPoint(0, side == 0 ? -1 : 1) : QPoint(side == 1 ? -1 : 1, 0);
        QPoint delta = horizontal ? QPoint(half, 0) : QPoint(0, half);
        QPoint base = body.topLeft() + (horizontal ? QPoint(along, side == 0 ? 0 : body.height())
                                                   : QPoint(side == 1 ? 0 : body.width(), along));
        tip = base + normal * arrow;
        if (arrow && half) {
            QPainterPath triangle;
            triangle.moveTo(base - delta - normal * 2);
            triangle.lineTo(tip);
            triangle.lineTo(base + delta - normal * 2);
            triangle.closeSubpath();
            shape = shape.united(triangle);
        }
        place(point);
        fade.stop();
        int delay = style.values.value("淡入时间");
        qreal opacity = (100 - style.values.value("透明度")) / 100.;
        setWindowOpacity(delay ? 0. : opacity);
        show();
        if (delay && opacity > 0)
            animate(opacity, delay);
        update();
    }
};

// The controller itself is a non-drawing designer component. It may have
// 可视 set to false and still manage balloons for controls on other windows.
class Balloon final : public QWidget, public Appearance {
    struct Link {
        QPointer<QWidget> target;
        QString text;
        int icon = -1;
        QRect region;
        bool toolbar = false;
    };
    QVector<Link> links;
    QTimer delay, timeout;
    Popup *popup;
    QPointer<QAction> action;
    int current = -1;
    QPoint pointer, anchor;
    bool shown = false, manual = false, visited = false, timed = false;
    quint64 serial = 0;
    QString message;
    int icon = -1;

    static bool valid(QWidget *w) { return w && !qobject_cast<QGroupBox *>(w); }
    void associate(const Link &link) {
        auto target = link.target.data();
        target->setMouseTracking(true);
        if (link.toolbar)
            for (auto button : target->findChildren<QToolButton *>())
                button->setMouseTracking(true);
        for (auto &old : links)
            if (old.target == target && old.region == link.region) {
                old = link;
                return;
            }
        if (current < 0) {
            links.erase(std::remove_if(links.begin(), links.end(), [](const Link &l) { return !l.target; }),
                        links.end());
        }
        links.append(link);
    }
    void dismiss(bool immediately = false) {
        delay.stop();
        timeout.stop();
        if (!shown)
            return;
        shown = manual = false;
        ++serial;
        popup->dismiss(immediately);
        QVariantList args;
        notify("提示框即将隐藏", args);
    }
    void restartTimer() {
        if (timed && !flags.value("禁止自动隐藏"))
            timeout.start(values.value("自动停留时间"));
        else
            timeout.stop();
    }
    bool showTip(QWidget *source, QPoint at, const QString &text, int picture, bool close) {
        if (!isEnabled())
            return false;
        QPointer<Balloon> self(this);
        QPointer<QWidget> control(source);
        dismiss(true);
        if (!self || shown || (source && !control))
            return false;
        auto sequence = ++serial;
        QVariantList args{source ? controlHandle(source) : 0, at.x(), at.y(), text};
        if (!notify("提示框即将弹出", args) || !self || sequence != serial || (source && !control))
            return false;
        message = args.value(3).toString();
        if (message.isEmpty())
            return false;
        auto coordinate = [&](int i) {
            return qBound(-1000000, args.value(i).toInt(), 1000000);
        };
        QPoint local(coordinate(1), coordinate(2));
        anchor = source ? source->mapToGlobal(local) : local;
        icon = picture;
        manual = !source;
        shown = true;
        timed = close;
        popup->setFont(font());
        popup->showAt(anchor, message, icon);
        restartTimer();
        return true;
    }
    void arrive() {
        if (current < 0 || manual || shown || !isEnabled())
            return;
        auto entry = links.value(current);
        auto target = entry.target.data();
        if (!target || !target->isVisible() || (!target->isEnabled() && !flags["组件被禁止时显示"]))
            return;
        if (!flags["窗口未激活时显示"] && !target->isActiveWindow())
            return;
        auto text = entry.text;
        if (entry.toolbar) {
            if (!action || action->isSeparator())
                return;
            auto tip = action->property("tip");
            text = tip.isValid() ? tip.toString() : action->toolTip();
        }
        visited = true;
        showTip(target, target->mapFromGlobal(pointer), text, entry.icon, true);
    }
    int find(QWidget *target, QPoint global, QAction *&tool) const {
        for (auto w = target; w; w = w->parentWidget()) {
            int fallback = -1;
            for (int i = 0; i < links.size(); ++i) {
                auto &entry = links.at(i);
                if (w != entry.target)
                    continue;
                auto p = w->mapFromGlobal(global);
                if (!w->rect().contains(p))
                    continue;
                if (entry.toolbar) {
                    auto bar = qobject_cast<QToolBar *>(w);
                    tool = bar ? bar->actionAt(p) : nullptr;
                    if (tool && !tool->isSeparator())
                        return i;
                    tool = nullptr;
                } else if (entry.region.isNull())
                    fallback = i;
                else if (entry.region.contains(p))
                    return i;
            }
            if (fallback >= 0)
                return fallback;
        }
        return -1;
    }
    void departed() {
        current = -1;
        action = nullptr;
        visited = false;
        delay.stop();
        if (!manual && flags["鼠标离开时隐藏"])
            dismiss();
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        auto type = event->type();
        if (type != QEvent::MouseMove && type != QEvent::Enter && type != QEvent::Leave &&
            type != QEvent::ToolTip && type != QEvent::MouseButtonPress && type != QEvent::KeyPress &&
            type != QEvent::WindowDeactivate && type != QEvent::Hide && type != QEvent::Wheel &&
            type != QEvent::Destroy)
            return false;
        auto w = qobject_cast<QWidget *>(object);
        if (!w)
            return false;
        if (w == popup || popup->isAncestorOf(w)) {
            if (type == QEvent::Enter && !manual && flags["鼠标悬停时隐藏"])
                dismiss();
            return false;
        }
        if (type == QEvent::MouseButtonPress || type == QEvent::KeyPress || type == QEvent::Wheel) {
            dismiss();
            return false;
        }
        if (type == QEvent::WindowDeactivate && !flags["窗口未激活时显示"]) {
            if (!manual)
                departed();
            return false;
        }
        if (type == QEvent::Hide || type == QEvent::Destroy) {
            if (w == window() && shown)
                dismiss(true);
            if (current >= 0 && links.at(current).target == w)
                departed();
            return false;
        }
        if (manual || !isEnabled() || links.isEmpty())
            return false;
        if (type == QEvent::Leave) {
            if (current >= 0 && links.at(current).target == w)
                departed();
            return false;
        }
        auto global = type == QEvent::MouseMove ? static_cast<QMouseEvent *>(event)->globalPos()
                      : type == QEvent::ToolTip ? static_cast<QHelpEvent *>(event)->globalPos()
                                                : QCursor::pos();
        QAction *tool = nullptr;
        int next = find(w, global, tool);
        if (next != current || tool != action) {
            QPointer<Balloon> self(this);
            departed();
            if (!self)
                return false;
            current = next;
            action = tool;
            if (current >= 0 && shown)
                dismiss(true);
            if (!self)
                return false;
        }
        if (next < 0)
            return false;
        pointer = global;
        if (shown) {
            if (flags["跟随鼠标"]) {
                anchor = pointer;
                popup->place(anchor);
            }
            if (type == QEvent::MouseMove)
                restartTimer();
        } else if (!visited || flags["可多次显示"]) {
            if (type == QEvent::ToolTip || !values["显示前延时"]) {
                delay.stop();
                arrive();
            } else
                delay.start(values["显示前延时"]);
        }
        return type == QEvent::ToolTip;
    }
    void changeEvent(QEvent *event) override {
        if (event->type() == QEvent::EnabledChange && !isEnabled())
            dismiss(true);
        QWidget::changeEvent(event);
    }

public:
    Balloon(const QJsonObject &config, QWidget *parent)
        : QWidget(parent), Appearance(config, true), popup(new Popup(*this, this)) {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setAttribute(Qt::WA_NoSystemBackground);
        delay.setSingleShot(true);
        timeout.setSingleShot(true);
        connect(&delay, &QTimer::timeout, this, [this] { arrive(); });
        connect(&timeout, &QTimer::timeout, this, [this] { dismiss(); });
        popup->clicked = [this](const QString &id) {
            QPointer<Balloon> self(this);
            dismiss();
            if (self && !id.isNull()) {
                QVariantList args{id};
                notify("自定义超链接被单击", args);
            }
        };
        qApp->installEventFilter(this);
    }
    ~Balloon() override {
        if (qApp)
            qApp->removeEventFilter(this);
        delete popup;
    }
    void changed() override {
        if (shown) {
            popup->showAt(anchor, message, icon);
            restartTimer();
        }
    }
    std::optional<QVariant> command(int op, const QVariantList &args) {
        auto widget = [&](int i) {
            return qobject_cast<QWidget *>(args.value(i).value<QObject *>());
        };
        auto number = [&](int i, int fallback = 0) {
            return args.value(i).isValid() ? args[i].toInt() : fallback;
        };
        auto target = widget(0);
        switch (op) {
            case 20: {
                if (!valid(target))
                    return false;
                QRect area;
                if (args.value(3).isValid() && args.value(4).isValid() && args.value(5).isValid() &&
                    args.value(6).isValid()) {
                    auto x = number(3), y = number(4), w = number(5), h = number(6);
                    if (w < 1 || h < 1 || qint64(x) + w > INT_MAX || qint64(y) + h > INT_MAX)
                        return false;
                    area = QRect(x, y, w, h);
                }
                associate({target, args.value(1).toString(), number(2, -1), area, false});
                return true;
            }
            case 21:
                if (!qobject_cast<QToolBar *>(target))
                    return false;
                associate({target, {}, -1, {}, true});
                return true;
            case 24:
                if (args.isEmpty())
                    return false;
                for (int i = 0; i < args.size(); ++i)
                    if (!valid(widget(i)))
                        return false;
                for (int i = 0; i < args.size(); ++i)
                    associate({widget(i), {}, -1, {}, false});
                return true;
            case 26:
                return showTip(nullptr, {number(0), number(1)}, args.value(2).toString(), number(3, -1),
                               args.value(4).toBool());
            default:
                return std::nullopt;
        }
    }
};
} // namespace

QWidget *makeIext5(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "简单超文本框")
        return new HtmlView(settings, parent);
    if (kind == "气球提示框")
        return new Balloon(settings, parent);
    return nullptr;
}
bool bindIext5(QObject *object, const QString &event, EventHandler handler) {
    auto view = dynamic_cast<Appearance *>(object);
    if (!view || (event != "自定义超链接被单击" &&
                  !(view->balloon && (event == "提示框即将弹出" || event == "提示框即将隐藏"))))
        return false;
    view->events[event] = std::move(handler);
    return true;
}
std::optional<QString> readIext5(QObject *object, const QString &key) {
    auto view = dynamic_cast<Appearance *>(object);
    return view ? view->read(key) : std::nullopt;
}
bool writeIext5(QObject *object, const QString &key, const QString &value) {
    auto view = dynamic_cast<Appearance *>(object);
    if (!view || !view->put(key, value))
        return false;
    view->changed();
    return true;
}
std::optional<QByteArray> readIext5Bytes(QObject *object, const QString &key) {
    auto view = dynamic_cast<Appearance *>(object);
    if (!view || !view->binary(key))
        return std::nullopt;
    return view->blobs.value(key);
}
bool writeIext5Bytes(QObject *object, const QString &key, const QByteArray &value) {
    auto view = dynamic_cast<Appearance *>(object);
    if (!view || !view->putBytes(key, value))
        return false;
    view->changed();
    return true;
}
std::optional<QVariant> iext5Command(QObject *object, int op, const QVariantList &args) {
    auto tip = dynamic_cast<Balloon *>(object);
    return tip ? tip->command(op, args) : std::nullopt;
}
} // namespace e::rt
