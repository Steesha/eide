#include "printer.hpp"
#include "../rt.hpp"
#include <QtPrintSupport/QPrintDialog>
#include <QtPrintSupport/QPrinterInfo>

namespace e::rt {
QPageSize printerPageSize(const QVariantList &args, const QPageSize &fallback,
                          const QList<QPageSize> &named) {
    bool numeric = false;
    auto name = args.value(2).toString();
    int kind = name.toInt(&numeric);
    if (name.isEmpty() || (numeric && !kind))
        return fallback;
    if (!numeric) {
        for (auto &size : named)
            if (size.name() == name || size.key() == name)
                return size;
        return {};
    }
    if (kind == -1) {
        int w = args.value(4).toInt(), h = args.value(5).toInt();
        if (w <= 0 || h <= 0 || w > 100000 || h > 100000)
            return {};
        return QPageSize(QSizeF(w / 10., h / 10.), QPageSize::Millimeter, {}, QPageSize::ExactMatch);
    }
    // Core IDs 1..16 predate the longer DMPAPER_* + 1000 list. Some
    // traditional sizes have no equivalent in QPageSize::PageSizeId.
    static const QSize mm[] = {{},         {297, 420}, {210, 297}, {148, 210}, {250, 354}, {182, 257},
                               {215, 275}, {146, 215}, {97, 151},  {216, 279}, {216, 355}, {184, 266},
                               {140, 216}, {279, 432}, {216, 279}, {432, 279}, {216, 330}};
    if (kind > 0 && kind < int(std::size(mm)))
        return QPageSize(QSizeF(mm[kind]), QPageSize::Millimeter, {}, QPageSize::ExactMatch);
    if (kind >= 1001 && kind <= 1119) {
        auto id = QPageSize::id(kind - 1000);
        if (id != QPageSize::Custom)
            return QPageSize(id);
    }
    return {};
}
namespace {
bool option(const QVariantList &args, int i) {
    return !args.value(i).isValid() || args[i].toInt() != 0;
}
} // namespace

struct Printer::Job {
    std::unique_ptr<QPrinter> printer;
    std::unique_ptr<QSaveFile> file;
    std::unique_ptr<QPdfWriter> pdf;
    std::unique_ptr<QProgressDialog> status;
    QElapsedTimer lastUpdate;
    QPagedPaintDevice *device = nullptr;
    QPainter painter;
};
Printer::Printer(const QJsonObject &props, QWidget *parent, const QStringList &options) : QWidget(parent) {
    sheet.setup(props, this);
    for (auto it = props.begin(); it != props.end(); ++it)
        if (auto n = field(it.key()))
            *n = it.value().toInt(*n);
    title = props["打印作业名"].toString();
    collate = props["多份打印方式"].toBool();
    testing = options.contains("--ecc-test");
    if (testing)
        for (auto &arg : options)
            if (arg.startsWith("--print-pdf="))
                pdfPath = arg.mid(12);
}
Printer::~Printer() {
    finish(false);
}
int *Printer::field(const QString &key) {
    static const QMap<QString, int Printer::*> fields{
        {"绘画单位", &Printer::unit},        {"打印份数", &Printer::copies},
        {"最小页号", &Printer::minimum},     {"最大页号", &Printer::maximum},
        {"首页页号", &Printer::first},       {"末页页号", &Printer::last},
        {"打印选择区", &Printer::selection}, {"左边空", &Printer::left},
        {"顶边空", &Printer::top},           {"右边空", &Printer::right},
        {"底边空", &Printer::bottom}};
    if (auto f = fields.value(key))
        return &(this->*f);
    return sheet.attribute(key);
}
int Printer::convert(int value, int direction) const {
    return job ? drawingUnits(value, direction, unit, *job->device) : 0;
}
int Printer::firstPage() const {
    return minimum == -1 ? 1 : qMax(1, first);
}
QRect Printer::area() const {
    if (!job)
        return {};
    auto d = job->device;
    auto margin = [&](int value, int direction) {
        return qBound(0, convert(value, direction), 10000000);
    };
    return QRect(0, 0, d->width(), d->height())
        .adjusted(margin(left, 1), margin(top, 2), -margin(right, 1), -margin(bottom, 2));
}
std::optional<QString> Printer::read(const QString &key) {
    if (key == "打印作业名")
        return title;
    if (key == "多份打印方式")
        return collate ? "真" : "假";
    if (key == "打印被中止") {
        ready();
        return aborted ? "真" : "假";
    }
    if (key == "当前页号")
        return QString::number(page);
    if (key == "已打印份数")
        return QString::number(copy);
    if (key == "打印区宽度")
        return QString::number(convert(qMax(0, area().width()), 3));
    if (key == "打印区高度")
        return QString::number(convert(qMax(0, area().height()), 4));
    if (key == "可视")
        return "假";
    if (auto value = field(key))
        return QString::number(*value);
    return {};
}
bool Printer::write(const QString &key, const QString &value) {
    if (key == "打印作业名")
        title = value;
    else if (key == "多份打印方式")
        collate = value == "真" || value.toInt() != 0;
    else if (key == "绘画单位")
        unit = qBound(0, value.toInt(), 5);
    else if (key == "可视")
        return true;
    else if (auto n = field(key))
        *n = value.toInt();
    else
        return false;
    return true;
}

bool Printer::begin(const QVariantList &args) {
    if (job || starting)
        return false;
    QScopedValueRollback<bool> guard(starting, true);
    aborted = false;
    auto nextJob = std::make_unique<Job>();
    auto &j = *nextJob;
    auto orientation = args.value(3).toInt() == 1 ? QPageLayout::Landscape : QPageLayout::Portrait;
    auto name = title.isEmpty() ? QString("未命名打印作业") : title;
    if (testing) {
        // Test processes never construct QPrinter or submit anything to a driver.
        if (pdfPath.isEmpty())
            return false;
        auto size = printerPageSize(args, QPageSize(QPageSize::A4));
        if (!size.isValid())
            return false;
        j.file = std::make_unique<QSaveFile>(pdfPath);
        if (!j.file->open(QIODevice::WriteOnly))
            return false;
        j.pdf = std::make_unique<QPdfWriter>(j.file.get());
        j.pdf->setTitle(name);
        j.pdf->setResolution(300);
        j.pdf->setPageLayout(QPageLayout(size, orientation, {}, QPageLayout::Millimeter));
        j.device = j.pdf.get();
    } else {
        if (QGuiApplication::platformName() == "offscreen" || QGuiApplication::platformName() == "minimal")
            return false;
        auto info = QPrinterInfo::defaultPrinter();
        j.printer = std::make_unique<QPrinter>(QPrinter::HighResolution);
        auto &p = *j.printer;
        p.setDocName(name);
        auto size = printerPageSize(args, p.pageLayout().pageSize(), info.supportedPageSizes());
        if (!size.isValid())
            return false;
        p.setPageSize(size);
        p.setPageOrientation(orientation);
        if (option(args, 0) || info.isNull()) {
            p.setCopyCount(qBound(1, copies, 9999));
            p.setCollateCopies(collate);
            QPrintDialog dialog(&p, window());
            if (minimum != -1) {
                int lo = qBound(1, minimum, INT_MAX - 1),
                    hi = maximum < 0 ? qMax(lo, 99999) : qMax(lo, maximum);
                dialog.setMinMax(lo, hi);
                if (first > 0 && last >= first)
                    dialog.setFromTo(qBound(lo, first, hi), qBound(lo, last, hi));
            }
            dialog.setOption(QAbstractPrintDialog::PrintPageRange, minimum != -1);
            dialog.setOption(QAbstractPrintDialog::PrintSelection, selection != -1);
            if (selection == 1)
                dialog.setPrintRange(QAbstractPrintDialog::Selection);
            if (dialog.exec() != QDialog::Accepted)
                return false;
            collate = p.collateCopies();
            if (copies != -1)
                copies = p.supportsMultipleCopies() ? 1 : p.copyCount();
            if (!p.supportsMultipleCopies())
                p.setCopyCount(1);
            if (minimum != -1) {
                first = p.printRange() == QPrinter::PageRange ? p.fromPage() : -1;
                last = p.printRange() == QPrinter::PageRange ? p.toPage() : -1;
            }
            if (selection != -1)
                selection = p.printRange() == QPrinter::Selection;
        }
        j.device = &p;
    }
    job = std::move(nextJob);
    if (area().isEmpty() || !j.painter.begin(j.device)) {
        job.reset();
        return false;
    }
    sheet.cursor = {};
    page = firstPage();
    copy = 1;
    if (!testing && option(args, 1)) {
        j.status = std::make_unique<QProgressDialog>(name, "取消打印", 0, 0, window());
        j.status->setWindowTitle("正在打印");
        j.status->setWindowModality(Qt::WindowModal);
        j.status->show();
        j.lastUpdate.start();
    }
    return true;
}
void Printer::finish(bool commit) {
    if (!job)
        return;
    auto previous = std::move(job);
    if (previous->status && previous->status->wasCanceled()) {
        aborted = true;
        commit = false;
    }
    if (!commit && previous->printer)
        previous->printer->abort();
    if (!previous->painter.end() && commit)
        aborted = true;
    if (previous->file) {
        previous->pdf.reset();
        if (commit && !aborted && !previous->file->commit())
            aborted = true;
    }
}
bool Printer::ready() {
    if (!job)
        return false;
    if (job->status && job->lastUpdate.elapsed() >= 50) {
        job->lastUpdate.restart();
        QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
        if (!job)
            return false;
    }
    if ((job->status && job->status->wasCanceled()) ||
        (job->printer && (job->printer->printerState() == QPrinter::Aborted ||
                          job->printer->printerState() == QPrinter::Error))) {
        aborted = true;
        finish(false);
    }
    return bool(job);
}
bool Printer::next(bool nextCopy) {
    if (!ready())
        return false;
    if ((nextCopy ? copy : page) == INT_MAX || !job->device->newPage()) {
        aborted = true;
        finish(false);
        return false;
    }
    if (nextCopy) {
        ++copy;
        page = firstPage();
    } else
        ++page;
    sheet.cursor = {};
    if (job->status)
        job->status->setLabelText(QString("第 %1 份，第 %2 页").arg(copy).arg(page));
    return true;
}

QVariant Printer::invoke(int op, QVariantList args) {
    auto n = [&](int i, int d = 0) {
        return args.value(i).isValid() ? args.at(i).toInt() : d;
    };
    switch (op) {
        case 307:
            return begin(args);
        case 308:
            finish(true);
            return {};
        case 309:
            finish(false);
            return {};
        case 310:
            return next(false);
        case 311:
            return next(true);
        case 330:
        case 331: {
            auto image = loadedImage(n(0));
            int pixels = op == 330 ? image.width() : image.height();
            return job ? convert(pixels, op == 330 ? 3 : 4) : pixels;
        }
        case 649:
            return convert(n(0), n(1));
        case 657:
            return job ? (job->printer ? job->printer->printerName() : QString("PDF")) : QString{};
    }
    if (!ready())
        return 0;
    auto coords = [&](int first, int count) {
        for (int i = 0; i < count; ++i) {
            int j = first + i;
            if (args.value(j).isValid())
                args[j] = qBound(-1000000, convert(n(j), i % 2 + 1), 1000000);
        }
    };
    auto bounds = area();
    if (bounds.isEmpty())
        return 0;
    sheet.font = font();
    if (sheet.font.pixelSize() > 0)
        sheet.font.setPointSizeF(sheet.font.pixelSize() * 72. / 96.);
    QScopedValueRollback<int> width(sheet.penWidth, convert(sheet.penWidth, 1));
    auto paint = [&](int code, const QVariantList &params) {
        auto &p = job->painter;
        p.save();
        p.translate(bounds.topLeft());
        p.setClipRect(QRect(QPoint{}, bounds.size()));
        auto result = sheet.paint(p, code, params);
        p.restore();
        return result;
    };
    if (op == 324) {
        QString line;
        for (const auto &arg : args)
            line += arg.toString();
        auto height = QFontMetrics(sheet.font, job->device).height();
        for (const auto &part : line.replace("\r\n", "\n").split('\n')) {
            if (sheet.cursor.y() > 0 && sheet.cursor.y() > bounds.height() - height && !next(false))
                return {};
            paint(110, {part});
        }
        return {};
    }
    if (op == 319 || op == 329) {
        auto &p = job->painter;
        p.save();
        p.translate(bounds.topLeft());
        p.setClipRect(QRect(QPoint{}, bounds.size()));
        if (op == 319) {
            coords(0, 4);
            QRect rect(n(0), n(1), n(2), n(3));
            int dir = n(4);
            if (dir < 1 || dir > 8)
                dir = 2;
            int axis = (dir - 1) % 4;
            bool fromRight = dir == 4 || dir == 6 || dir == 7,
                 fromBottom = dir == 5 || dir == 7 || dir == 8;
            QPoint from =
                rect.topLeft() + QPoint(fromRight ? rect.width() : 0, fromBottom ? rect.height() : 0);
            int half = qMin(rect.width(), rect.height());
            int dx = axis == 0 ? 0 : axis == 1 ? rect.width() : half;
            int dy = axis == 0 ? rect.height() : axis == 1 ? 0 : half;
            QLinearGradient gradient(from, from + QPoint(fromRight ? -dx : dx, fromBottom ? -dy : dy));
            for (int i = 5; i < args.size(); ++i)
                gradient.setColorAt(double(i - 5) / (args.size() - 6), rgbOf(n(i)));
            if (!rect.isEmpty())
                p.fillRect(rect, gradient);
        } else {
            auto image = loadedImage(n(0));
            coords(1, 4);
            if (!n(6) && image.hasAlphaChannel()) {
                auto opaque = checkedImage(image.size());
                if (!opaque.isNull()) {
                    opaque.fill(Qt::white);
                    QPainter(&opaque).drawImage(0, 0, image);
                    image = opaque;
                }
            }
            if (!image.isNull())
                blitImage(p, QRect(n(1), n(2), n(3, image.width()), n(4, image.height())), image, n(5));
        }
        p.restore();
        return {};
    }
    if (op < 312 || op > 328)
        error("未知打印机命令");
    if (op == 312 || op == 323 || op == 326)
        coords(0, 2);
    else if (op >= 315 && op <= 317)
        coords(0, 8);
    else if (op == 321)
        coords(0, 6);
    else if (op == 322) {
        auto points = args.value(0).toList();
        for (int i = 0; i < points.size(); ++i)
            points[i] = qBound(-1000000, convert(points[i].toInt(), i % 2 + 1), 1000000);
        args[0] = points;
    } else if (op < 322)
        coords(0, 4);
    static constexpr int operations[] = {98,  99,  100, 101, 102, 103, 104, 0,  105,
                                         106, 108, 109, 110, 111, 112, 113, 114};
    auto result = paint(operations[op - 312], args);
    if (op == 327 || op == 328)
        return convert(result.toInt(), op == 327 ? 3 : 4);
    return {};
}
} // namespace e::rt
