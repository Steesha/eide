#include "chart.hpp"
#include "printer.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <algorithm>
#include <cmath>

namespace e::rt {
extern "C" i32 e_load_image(Object *, i32);
extern "C" void e_free_image(i32);
namespace {
enum Kind { Bar, Pie, Line };
constexpr int maxItems = 100, maxValue = 10000000;
struct Legend {
    QString title;
    int color = 0;
    QVector<double> values;
};
const QMap<QString, int> limits{{"显示小数位", 10},
                                {"Y轴最大值", maxValue},
                                {"Y轴刻度数", 100},
                                {"饼图立体厚度", 1000},
                                {"表面长短轴比", 5}};
const QSet<QString> fontKeys{"标题字体", "标注字体", "图例字体"};
QByteArray defaultFont(bool title) {
    QByteArray data(60, 0);
    qToLittleEndian<qint32>(title ? -16 : -12, data.data());
    qToLittleEndian<qint32>(title ? 700 : 400, data.data() + 16);
    data[23] = char(134);
    auto face = ansi("宋体");
    data.replace(28, face.size(), face);
    return data;
}
int seriesColor(int index) {
    // COLORREF is ordered BBGGRR. Keep generated series legible on white.
    static constexpr int palette[] = {0x0000ff, 0x0a0ac8, 0xff8000, 0x008040,
                                      0x00aaff, 0xaa00aa, 0x606060, 0x808000};
    if (index < int(std::size(palette)))
        return palette[index];
    return colorOf(QColor::fromHsv(index * 137 % 360, 170, 200));
}

struct ChartData {
    const Kind kind;
    int index = 0, x = 0;
    QVector<Legend> legends;
    QVector<QString> marks;
    QMap<QString, QByteArray> assets;
    QMap<QString, QVariant> props{{"有无边框", false}, {"边框颜色", 0},     {"背景颜色", defaultColor},
                                  {"拉伸底图", false}, {"显示标题", true},  {"标题颜色", 0},
                                  {"显示图例", true},  {"图例字体颜色", 0}, {"显示小数位", 0}};
    explicit ChartData(Kind type) : kind(type) {
        props["标题文字"] = kind == Pie ? "易语言饼形图" : kind == Line ? "易语言曲线图" : "易语言柱状图";
        assets["标题字体"] = defaultFont(true);
        assets["图例字体"] = defaultFont(false);
        assets["背景图片"] = {};
        if (kind != Line)
            props["三维图形"] = true;
        if (kind == Pie) {
            props["单位"] = "万元";
            props["饼图立体厚度"] = 0;
            props["表面长短轴比"] = 0;
            props["显示饼图边界线"] = false;
        } else {
            props["X轴单位"] = "月份";
            props["Y轴单位"] = "万元";
            props["标注颜色"] = 0;
            props["Y轴最大值"] = 100;
            props["Y轴刻度数"] = 10;
            props["显示标注"] = true;
            props["提示文本"] = "$"
                                "{v}";
            assets["标注字体"] = defaultFont(false);
        }
        resizeData(1, 1);
        marks[0] = "一月";
        legends[0].title = kind == Pie ? "数据项1" : "销售金额";
        legends[0].color = kind == Pie ? 0xff0000 : 0xff;
        legends[0].values[0] = 10;
    }
    void resizeData(int count, int n) {
        int old = legends.size();
        legends.resize(count);
        marks.resize(n);
        for (int i = 0; i < count; ++i) {
            if (i >= old)
                legends[i].color = seriesColor(i);
            legends[i].values.resize(n);
        }
        index = qMin(index, count - 1);
        x = qMin(x, n - 1);
    }
    int number(const QString &name) const { return props.value(name).toInt(); }
    QString string(const QString &name) const { return props.value(name).toString(); }
    QString format(double value) const { return QString::number(value, 'f', number("显示小数位")); }
    QColor ink(const QString &key, QColor fallback = Qt::black) const {
        auto value = number(key);
        return value == defaultColor ? fallback : rgbOf(value);
    }
    std::optional<QString> read(QString name) const {
        if (name == "图例文字颜色")
            name = "图例字体颜色";
        if (name == "图例数量")
            return QString::number(legends.size());
        if (name == "当前图例索引")
            return QString::number(index);
        if (name == "当前图例文字")
            return legends[index].title;
        if (name == "当前图例颜色")
            return QString::number(legends[index].color);
        if (name == "当前数据值")
            return QString::number(legends[index].values[x], 'g', 17);
        if (kind != Pie) {
            if (name == "X轴标注数量")
                return QString::number(marks.size());
            if (name == "当前X轴标注索引")
                return QString::number(x);
            if (name == "当前X轴标注文字")
                return marks.at(x);
        }
        const auto it = props.constFind(name);
        if (it == props.constEnd())
            return std::nullopt;
        if (it->type() == QVariant::Bool)
            return it->toBool() ? "真" : "假";
        return it->toString();
    }
    bool write(QString name, const QString &value) {
        if (name == "图例文字颜色")
            name = "图例字体颜色";
        const int n = value.toInt();
        if (name == "图例数量") {
            if (n > 0 && n <= maxItems)
                resizeData(n, marks.size());
        } else if (name == "当前图例索引") {
            if (n >= 0 && n < legends.size())
                index = n;
        } else if (name == "当前图例文字")
            legends[index].title = value;
        else if (name == "当前图例颜色")
            legends[index].color = n;
        else if (name == "当前数据值") {
            bool ok = false;
            const auto numeric = value.toDouble(&ok);
            if (ok && std::isfinite(numeric) && numeric >= 0 && numeric <= maxValue)
                legends[index].values[x] = numeric;
        } else if (kind != Pie && name == "X轴标注数量") {
            if (n > 0 && n <= maxItems)
                resizeData(legends.size(), n);
        } else if (kind != Pie && name == "当前X轴标注索引") {
            if (n >= 0 && n < marks.size())
                x = n;
        } else if (kind != Pie && name == "当前X轴标注文字")
            marks[x] = value;
        else {
            auto it = props.find(name);
            if (it == props.end())
                return false;
            if (it->type() == QVariant::Bool)
                *it = n != 0 || value == "真" || value.compare("true", Qt::CaseInsensitive) == 0;
            else if (it->type() == QVariant::String)
                *it = value;
            else if (!limits.contains(name) || (n >= 0 && n <= limits.value(name)))
                *it = n;
        }
        return true;
    }
    bool loadLegacy(const QByteArray &data);
};

// Older .e forms keep a packed little-endian chart after the shared widget
// fields. Read into a fresh model so truncated or unfamiliar layouts never
// leave a partially loaded chart. Lengths are byte counts, including for GB text.
bool ChartData::loadLegacy(const QByteArray &data) {
    QDataStream stream(data);
    stream.setByteOrder(QDataStream::LittleEndian);
    auto integer = [&] {
        qint32 v = 0;
        stream >> v;
        return v;
    };
    auto blob = [&] {
        int n = integer();
        if (n < 0 || n > stream.device()->bytesAvailable()) {
            stream.setStatus(QDataStream::ReadCorruptData);
            return QByteArray{};
        }
        return stream.device()->read(n);
    };
    auto label = [&] {
        return decode(blob());
    };
    if (integer() != 1)
        return false;
    stream.skipRawData(8); // designer's logical width and height
    props["显示标题"] = integer() != 0;
    if (kind != Line)
        props["三维图形"] = integer() != 0;
    write("显示小数位", QString::number(integer()));
    if (kind == Pie)
        props["显示饼图边界线"] = integer() != 0;
    else {
        write("Y轴刻度数", QString::number(integer()));
        write("Y轴最大值", QString::number(integer()));
    }
    props["显示图例"] = integer() != 0;
    int n = kind == Pie ? 1 : integer();
    int count = integer();
    if (n < 1 || n > maxItems || count < 1 || count > maxItems)
        return false;
    resizeData(count, n);
    if (kind == Pie) {
        write("饼图立体厚度", QString::number(integer()));
        write("表面长短轴比", QString::number(integer()));
    }
    for (auto &legend : legends)
        legend.color = integer();
    props["有无边框"] = integer() != 0;
    props["边框颜色"] = integer();
    props["背景颜色"] = integer();
    props["标题颜色"] = integer();
    if (kind != Pie)
        props["标注颜色"] = integer();
    props["图例字体颜色"] = integer();
    if (integer() != count * n)
        return false;
    for (int j = 0; j < n; ++j)
        for (auto &legend : legends) {
            double v = 0;
            stream >> v;
            if (!std::isfinite(v) || v < 0 || v > maxValue)
                return false;
            legend.values[j] = v;
        }
    if (kind != Pie)
        for (auto &mark : marks)
            mark = label();
    for (auto &legend : legends)
        legend.title = label();
    for (QString name : {"背景图片", "标题字体", "标注字体", "图例字体"}) {
        if (!assets.contains(name))
            continue;
        const auto bytes = blob();
        if (bytes.isEmpty())
            continue;
        if (name != "背景图片" && bytes.size() != 60)
            return false;
        assets[name] = bytes;
    }
    if (kind == Pie)
        props["单位"] = label();
    else {
        props["X轴单位"] = label();
        props["Y轴单位"] = label();
    }
    props["标题文字"] = label();
    return stream.status() == QDataStream::Ok;
}

ChartData chartData(Kind kind, const QJsonObject &settings) {
    ChartData data(kind);
    if (settings.contains("原属性") &&
        !data.loadLegacy(QByteArray::fromBase64(settings["原属性"].toString().toLatin1())))
        return ChartData(kind);
    return data;
}
class Chart final : public QWidget {
    ChartData data;
    QImage backdrop;
    struct Hit {
        QRectF shape;
        double value;
    };
    QVector<Hit> hits;
    QFont face(const QString &name) const {
        auto result = logFont(data.assets.value(name), font());
        if (result.family() == "宋体") {
#if defined(Q_OS_MACOS)
            result.setFamily("Songti SC");
#elif !defined(Q_OS_WIN)
            result.setFamily("serif");
#endif
        }
        return result;
    }
    void layoutLegend(QPainter &p, QRectF &area) const;
    void cartesian(QPainter &p, QRectF area, QVector<Hit> *regions) const;
    void pie(QPainter &p, QRectF area) const;
    void draw(QPainter &p, QVector<Hit> *regions) const;
    void paintEvent(QPaintEvent *) override {
        hits.clear();
        QPainter painter(this);
        draw(painter, &hits);
    }
    bool event(QEvent *event) override {
        if (event->type() == QEvent::ToolTip && data.kind != Pie) {
            auto help = static_cast<QHelpEvent *>(event);
            auto text = data.string("提示文本");
            if (!text.isEmpty())
                for (auto i = hits.crbegin(); i != hits.crend(); ++i) {
                    if (!i->shape.contains(help->pos()))
                        continue;
                    text.replace("$"
                                 "{v}",
                                 data.format(i->value));
                    QToolTip::showText(help->globalPos(), Qt::convertFromPlainText(text), this,
                                       i->shape.toAlignedRect());
                    return true;
                }
            QToolTip::hideText();
            event->ignore();
            return true;
        }
        return QWidget::event(event);
    }

public:
    Chart(Kind kind, const QJsonObject &settings, QWidget *parent)
        : QWidget(parent), data(chartData(kind, settings)) {
        // JSON objects are unordered. Create the matrix before assigning its cursor or cell.
        const QStringList order{"图例数量", "X轴标注数量", "当前图例索引", "当前X轴标注索引"};
        for (auto &name : order)
            if (settings.contains(name))
                data.write(name, settings[name].toVariant().toString());
        for (auto i = settings.begin(); i != settings.end(); ++i)
            if (!order.contains(i.key()))
                data.write(i.key(), i.value().toVariant().toString());
        for (auto &name : fontKeys) {
            auto raw = QByteArray::fromHex(settings[name + "数据"].toString().toLatin1());
            if (raw.size() == 60 && data.assets.contains(name))
                data.assets[name] = raw;
        }
        if (settings.contains("背景图片"))
            data.assets["背景图片"] = QByteArray::fromBase64(settings["背景图片"].toString().toLatin1());
        backdrop = decodeImage(data.assets["背景图片"]);
    }
    Kind kind() const { return data.kind; }
    std::optional<QString> read(const QString &key) const { return data.read(key); }
    bool write(const QString &key, const QString &value) {
        if (!data.write(key, value))
            return false;
        if (key != "当前图例索引" && key != "当前X轴标注索引")
            update();
        return true;
    }
    std::optional<QByteArray> bytes(const QString &key) const {
        if (!data.assets.contains(key))
            return std::nullopt;
        return data.assets.value(key);
    }
    bool writeBytes(const QString &key, const QByteArray &value) {
        if (!data.assets.contains(key))
            return false;
        if (key == "背景图片")
            backdrop = decodeImage(value);
        else if (!value.isEmpty() && value.size() != 60)
            return false;
        data.assets[key] = value;
        update();
        return true;
    }
    void print(Printer *target, const QVariantList &args) const;
};

void Chart::draw(QPainter &p, QVector<Hit> *regions) const {
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setClipRect(rect());
    p.fillRect(rect(), data.ink("背景颜色", Qt::white));
    if (!backdrop.isNull()) {
        if (data.number("拉伸底图"))
            p.drawImage(rect(), backdrop);
        else
            p.drawImage(0, 0, backdrop);
    }
    if (data.number("有无边框")) {
        p.setPen(data.ink("边框颜色"));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    if (width() < 30 || height() < 30)
        return;
    QRectF area = QRectF(rect()).adjusted(7, 5, -7, -6);
    auto title = data.string("标题文字");
    if (data.number("显示标题") && !title.isEmpty()) {
        p.setPen(data.ink("标题颜色"));
        p.setFont(face("标题字体"));
        const auto metrics = p.fontMetrics();
        double h = metrics.height() + 2;
        p.drawText(QRectF(area.left(), area.top(), area.width(), h), Qt::AlignCenter,
                   metrics.elidedText(title, Qt::ElideRight, int(area.width())));
        area.adjust(0, h + 3, 0, 0);
    }
    if (area.width() < 20 || area.height() < 20)
        return;
    if (data.number("显示图例"))
        layoutLegend(p, area);
    p.setRenderHint(QPainter::Antialiasing);
    if (data.kind == Pie)
        pie(p, area);
    else
        cartesian(p, area, regions);
}

void Chart::layoutLegend(QPainter &p, QRectF &area) const {
    p.setFont(face("图例字体"));
    const auto metrics = p.fontMetrics();
    const auto &series = data.legends;
    int row = metrics.height() + 4, side = qBound(6, metrics.height() - 4, 18), w = 0;
    for (auto &s : series)
        w = qMax(w, metrics.horizontalAdvance(s.title));
    if (area.width() < 88 || row > area.height())
        return;
    const int cols = qMax(1, qCeil(series.size() * double(row) / area.height()));
    const int cell = qMin(w + side + 8, int(area.width() * 0.4) / cols);
    if (cell < side + 4)
        return;
    const int rows = (series.size() + cols - 1) / cols;
    auto start = QPointF(area.right() - cols * cell, area.center().y() - row * rows / 2.);
    for (int i = 0; i < series.size(); ++i) {
        QPointF pt = start + QPointF((i / rows) * cell, (i % rows) * row);
        QRectF key(pt + QPointF(0, (row - side) / 2.), QSizeF(side, side));
        auto color = rgbOf(series[i].color);
        if (data.kind == Line) {
            p.setPen(QPen(color, 2));
            p.drawLine(QPointF(key.left(), key.center().y()), QPointF(key.right(), key.center().y()));
            p.setBrush(color);
            p.drawEllipse(key.center(), 2, 2);
        } else {
            p.setPen(color.darker(150));
            p.setBrush(color);
            p.drawRect(key);
        }
        p.setPen(data.ink("图例字体颜色"));
        auto space = cell - side - 5;
        p.drawText(QRectF(pt + QPointF(side + 4, 0), QSizeF(space, row)), Qt::AlignVCenter | Qt::AlignLeft,
                   metrics.elidedText(series[i].title, Qt::ElideRight, space));
    }
    p.setBrush(Qt::NoBrush);
    area.setRight(start.x() - 8);
}

double axisMaximum(const ChartData &data) {
    if (int value = data.number("Y轴最大值"))
        return value;
    double peak = 0;
    for (auto &s : data.legends)
        for (auto v : s.values)
            peak = qMax(peak, v);
    if (peak <= 0)
        return 1;
    auto step = std::pow(10., std::floor(std::log10(peak)));
    if (step == 0)
        return peak;
    return std::ceil(peak / step) * step;
}
void Chart::cartesian(QPainter &p, QRectF area, QVector<Hit> *regions) const {
    p.setFont(face("标注字体"));
    const auto metrics = p.fontMetrics();
    const double line = metrics.height() + 1;
    const auto maximum = axisMaximum(data);
    const auto unitX = data.string("X轴单位"), unitY = data.string("Y轴单位");
    const bool labels = data.number("显示标注");
    const int n = data.marks.size(), count = data.legends.size();
    const int ticks = data.number("Y轴刻度数");
    const bool bars = data.kind == Bar;
    const int decimals =
        qMax(data.number("显示小数位"),
             ticks > 0 ? qBound(0, int(std::ceil(std::log10(ticks) - std::log10(maximum))), 10) : 0);
    auto tickLabel = [&](double value) {
        return QString::number(value, 'f', decimals);
    };
    const int gutter =
        qMin(int(area.width() / 3),
             qMax(metrics.horizontalAdvance(tickLabel(maximum)), metrics.horizontalAdvance(unitY)) + 7);
    const int end = unitX.isEmpty() ? 2 : qMin(int(area.width() / 4), metrics.horizontalAdvance(unitX) + 4);
    QRectF plot =
        area.adjusted(gutter, labels || !unitY.isEmpty() ? line + 6 : line / 2 + 2, -end, -line - 4);
    if (plot.width() < 10 || plot.height() < 10)
        return;
    const auto ink = data.ink("标注颜色");
    const double step = plot.width() / n;
    const double bar = step * .75 / count;
    const double depth = data.number("三维图形") ? qMin(7., bar * .26) : 0;
    if (depth > 0)
        plot.adjust(0, depth, -depth, 0);
    p.setPen(ink);
    auto elide = [&](const QString &text, double w) {
        return metrics.elidedText(text, Qt::ElideRight, int(w));
    };
    p.drawText(QRectF(area.left(), area.top(), gutter, line), Qt::AlignCenter, elide(unitY, gutter));
    p.drawText(QRectF(plot.right() + depth, plot.bottom() + 4, end, line), Qt::AlignCenter,
               elide(unitX, end));
    const auto point = [&](int j, double value) {
        return QPointF(plot.left() + (j + .5) * plot.width() / n,
                       plot.bottom() - qMin(1., value / maximum) * plot.height());
    };
    int stride = ticks ? qMax(1, qCeil(ticks * line / plot.height())) : 1;
    for (int i = 0; i <= ticks; ++i) {
        auto fraction = ticks ? double(i) / ticks : 0;
        auto y = plot.bottom() - fraction * plot.height();
        if (i > 0 && plot.height() / ticks >= 2) {
            p.setPen(QPen(QColor(180, 180, 180), .7, Qt::DashLine));
            p.drawLine(QPointF(plot.left(), y), QPointF(plot.right() + depth, y));
        }
        if (i != 0 && (ticks - i) % stride)
            continue;
        p.setPen(ink);
        p.drawLine(QPointF(plot.left() - 3, y), QPointF(plot.left(), y));
        p.drawText(QRectF(area.left(), y - line / 2, gutter - 5, line), Qt::AlignRight | Qt::AlignVCenter,
                   elide(tickLabel(fraction * maximum), gutter - 5));
    }
    p.setPen(QPen(ink, 1));
    p.drawLine(plot.topLeft(), plot.bottomLeft());
    p.drawLine(plot.bottomLeft(), plot.bottomRight() + QPointF(depth, 0));
    for (int j = 0; j < n; ++j) {
        auto center = point(j, 0);
        p.drawLine(center, center + QPointF(0, 3));
        if (step >= 8)
            p.drawText(QRectF(center.x() - step / 2, center.y() + 4, step, line), Qt::AlignCenter,
                       elide(data.marks[j], step));
    }
    QVector<QRectF> used;
    for (int i = 0; i < count; ++i) {
        auto &s = data.legends[i];
        auto color = rgbOf(s.color);
        if (!bars) {
            QPolygonF curve;
            for (int j = 0; j < n; ++j)
                curve << point(j, s.values[j]);
            p.setPen(QPen(color, 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPolyline(curve);
        }
        for (int j = 0; j < n; ++j) {
            const auto value = s.values[j];
            QPointF top = point(j, value);
            if (bars) {
                top.rx() += bar * (i - (count - 1) * .5);
                auto w = qMax(.15, bar * .92);
                QRectF column(top.x() - w / 2, top.y(), w, plot.bottom() - top.y());
                if (value > 0) {
                    p.setPen(QPen(color.darker(140), qMin(.8, w / 8)));
                    p.setBrush(color);
                    p.drawRect(column);
                    if (depth > 0) {
                        QPointF shift(depth, -depth);
                        p.setBrush(color.darker(155));
                        p.drawPolygon(QPolygonF() << column.topRight() << column.topRight() + shift
                                                  << column.bottomRight() + shift << column.bottomRight());
                        p.setBrush(color.lighter(145));
                        p.drawPolygon(QPolygonF() << column.topLeft() << column.topLeft() + shift
                                                  << column.topRight() + shift << column.topRight());
                    }
                }
                if (regions)
                    regions->append({column.adjusted(0, -depth - 1, depth, 1), value});
                top += QPointF(depth / 2, -depth);
            } else {
                p.setPen(QPen(color, 1.7));
                p.setBrush(Qt::white);
                p.drawEllipse(top, 3, 3);
                if (regions)
                    regions->append({QRectF(top - QPointF(5, 5), QSizeF(10, 10)), value});
            }
            if (!labels || (bars ? bar : step) < 8)
                continue;
            auto text = data.format(value);
            int w = metrics.horizontalAdvance(text) + 2;
            QRectF bound(top.x() - w / 2., top.y() - line - (bars ? 2 : 5), w, line);
            if (!area.contains(bound) ||
                std::any_of(used.cbegin(), used.cend(), [&](QRectF b) { return b.intersects(bound); }))
                continue;
            used << bound;
            p.setPen(ink);
            p.drawText(bound, Qt::AlignCenter, text);
        }
    }
}

void Chart::pie(QPainter &p, QRectF area) const {
    const auto &series = data.legends;
    double total = 0;
    for (auto &s : series)
        total += s.values.first();
    if (total <= 0)
        return;
    bool view3d = data.number("三维图形"), border = data.number("显示饼图边界线");
    area.adjust(3, 3, -3, -3);
    double depth = 0;
    if (view3d) {
        int thickness = data.number("饼图立体厚度");
        depth = thickness ? thickness * logicalDpiY() / 2540. : qMin(18., area.height() * .12);
        depth = qMin(depth, area.height() * .6);
    }
    area.adjust(0, 0, 0, -depth);
    double ratio = data.number("表面长短轴比");
    if (!ratio)
        ratio = view3d ? qBound(1., area.width() / area.height(), 2.5) : 1.;
    auto h = qMin(area.height(), area.width() / ratio);
    QRectF oval(0, 0, h * ratio, h);
    oval.moveCenter(area.center());
    auto center = oval.center();
    auto radial = [&](double degrees, double r = 1.) {
        auto angle = qDegreesToRadians(degrees);
        return center +
               QPointF(std::cos(angle) * oval.width(), -std::sin(angle) * oval.height()) * (.5 * r);
    };
    p.setFont(face("图例字体"));
    const auto metrics = p.fontMetrics();
    QVector<QRectF> used;
    for (int pass = depth > 0 ? 0 : 1; pass < 3; ++pass) {
        double start = 0;
        for (auto &s : series) {
            double value = s.values.first();
            if (value <= 0)
                continue;
            auto color = rgbOf(s.color);
            auto sweep = value / total * 360.;
            auto end = start + sweep;
            if (border)
                p.setPen(QPen(Qt::black, .8));
            else
                p.setPen(Qt::NoPen);
            if (pass == 0 && end > 180) {
                double a = qMax(180., start);
                QPainterPath side;
                side.moveTo(radial(a));
                side.arcTo(oval, a, end - a);
                side.lineTo(radial(end) + QPointF(0, depth));
                side.arcTo(oval.translated(0, depth), end, a - end);
                side.closeSubpath();
                p.setBrush(color.darker(150));
                p.drawPath(side);
            } else if (pass == 1) {
                p.setBrush(color);
                if (value == total)
                    p.drawEllipse(oval);
                else {
                    QPainterPath wedge;
                    wedge.moveTo(center);
                    wedge.arcTo(oval, start, sweep);
                    wedge.closeSubpath();
                    p.drawPath(wedge);
                }
            } else if (pass == 2) {
                auto label = data.format(value) + data.string("单位");
                QRectF bound(0, 0, metrics.horizontalAdvance(label) + 2, metrics.height() + 1);
                bound.moveCenter(value == total ? center : radial(start + sweep * .5, .58));
                if (oval.contains(bound) && std::none_of(used.cbegin(), used.cend(),
                                                         [&](QRectF b) { return b.intersects(bound); })) {
                    used << bound;
                    p.setPen(qGray(color.rgb()) > 132 ? Qt::black : Qt::white);
                    p.drawText(bound, Qt::AlignCenter, label);
                }
            }
            start = end;
        }
    }
}

void Chart::print(Printer *printer, const QVariantList &args) const {
    if (!printer || width() < 1 || height() < 1 ||
        printer->read("打印区宽度").value_or(QString{}).toInt() <= 0)
        return;
    auto arg = [&](int i, int fallback = 0) {
        return args.value(i).isValid() ? args.at(i).toInt() : fallback;
    };
    int w = arg(3, width()), h = arg(4, height());
    if (w <= 0 || h <= 0)
        return;
    // Draw directly at the target resolution where possible. Bound raster
    // memory even for a very large page or a high-resolution printer.
    const int dx = printer->invoke(649, {w, 1}).toInt(), dy = printer->invoke(649, {h, 2}).toInt();
    if (dx <= 0 || dy <= 0)
        return;
    const double scale = std::min({1., 8192. / qMax(dx, dy), std::sqrt(8000000. / (double(dx) * dy))});
    auto image = checkedImage({qMax(1, qRound(dx * scale)), qMax(1, qRound(dy * scale))});
    if (image.isNull())
        return;
    QPainter painter(&image);
    painter.scale(double(image.width()) / width(), double(image.height()) / height());
    draw(painter, nullptr);
    painter.end();
    Text bytes(bitmap(image, 24));
    if (auto id = e_load_image(&bytes, 0)) {
        printer->invoke(329, {id, arg(1), arg(2), w, h, 0, false});
        e_free_image(id);
    }
}
} // namespace

QWidget *makeChart(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind == "柱状图控件")
        return new Chart(Bar, settings, parent);
    if (kind == "饼形图控件")
        return new Chart(Pie, settings, parent);
    if (kind == "曲线图控件")
        return new Chart(Line, settings, parent);
    return nullptr;
}
bool bindChart(QObject *, const QString &, EventHandler) {
    // These controls expose only the standard window component events.
    return false;
}
std::optional<QString> readChart(QObject *object, const QString &key) {
    if (auto chart = dynamic_cast<Chart *>(object))
        return chart->read(key);
    return std::nullopt;
}
bool writeChart(QObject *object, const QString &key, const QString &value) {
    auto chart = dynamic_cast<Chart *>(object);
    return chart && chart->write(key, value);
}
std::optional<QByteArray> chartBytes(QObject *object, const QString &key) {
    if (auto chart = dynamic_cast<Chart *>(object))
        return chart->bytes(key);
    return std::nullopt;
}
bool writeChartBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto chart = dynamic_cast<Chart *>(object);
    return chart && chart->writeBytes(key, value);
}
std::optional<QVariant> chartCommand(QObject *object, int op, const QVariantList &args) {
    auto chart = dynamic_cast<Chart *>(object);
    if (!chart || op != int(chart->kind()))
        return std::nullopt;
    chart->print(dynamic_cast<Printer *>(args.value(0).value<QObject *>()), args);
    return QVariant{};
}
} // namespace e::rt
