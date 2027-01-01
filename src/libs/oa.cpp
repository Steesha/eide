#include "oa.hpp"
#include "drawing.hpp"
#include "fonts.hpp"
#include "variant.hpp"
#include "../platform/office.hpp"
#include <QtPrintSupport>
#include <cmath>

namespace e::rt {
namespace {
using office::arg;
using office::string;
using office::path;
using office::Element;
using office::child;
using office::children;
using office::append;
using office::ensure;
using office::setText;
using office::joinedText;
using office::extension;
using office::colorName;
using office::colorValue;
constexpr int cellLimit = 65536, pageLimit = 128, objectLimit = 512, textLimit = 4 * 1024 * 1024;
constexpr int aliasRole = Qt::UserRole + 1, typeRole = aliasRole + 1, choicesRole = typeRole + 1,
              lineRole = choicesRole + 1;
const QStringList properties{"文本框自动增高", "右键菜单", "工作表菜单",
                             "水平标尺",       "垂直标尺", "打印参数设置对话框"};
const QStringList objectNames{"按钮",   "圆",       "",       "圆锥",   "曲线", "折线",   "十字多边形",
                              "立方体", "圆柱",     "椭圆",   "四角星", "图片", "直线",   "五角星",
                              "多边形", "正多边形", "棱锥",   "矩形",   "",     "旋转字", "圆角矩形",
                              "Tab",    "文字圆",   "文本框", "水印",   "图表"};
const QVector<Qt::Alignment> horizontal{Qt::AlignLeft, Qt::AlignHCenter, Qt::AlignRight, Qt::AlignJustify,
                                        Qt::AlignJustify};
const QVector<Qt::Alignment> vertical{Qt::AlignTop, Qt::AlignVCenter, Qt::AlignBottom};
int pixels(int tenthMM) {
    return qRound(double(tenthMM) * 96. / 254.);
}
int units(int px) {
    return qRound(double(px) * 254. / 96.);
}
QRect deviceRect(QRect rect) {
    return {pixels(rect.left()), pixels(rect.top()), pixels(rect.width()), pixels(rect.height())};
}
QColor color(int value) {
    return QColor("#" + colorName(value));
}
int bgr(const QColor &color) {
    return colorValue(color.name());
}
QString cellName(int row, int column) {
    QString label;
    for (int n = column + 1; n > 0; n = (n - 1) / 26)
        label.prepend(QChar('A' + (n - 1) % 26));
    return label + QString::number(row + 1);
}
QByteArray fontData(QFont font) {
    auto *value = decodeFont({}, font);
    auto data = encodeFont(value);
    release(value);
    return data;
}
class Editor;
struct Handle final : NativeObject {
    QPointer<Editor> editor;
    Handle *clone() const override { return new Handle(*this); }
    QVariant call(int op, const QVariantList &args = {});
};
// Only plain text enters from the clipboard. Never delegate loading a URL
// from document markup to QTextDocument or a system application.
class TextArea final : public QTextEdit {
    QVariant loadResource(int, const QUrl &) override { return {}; }
    void insertFromMimeData(const QMimeData *source) override {
        insertPlainText(source->text().left(qMax(0, textLimit - document()->characterCount())));
    }

public:
    explicit TextArea(QWidget *parent) : QTextEdit(parent) {
        setAcceptRichText(false);
        setAcceptDrops(false);
        setFrameStyle(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setStyleSheet("QTextEdit { background: transparent; color: black; }");
    }
};

class Art final : public QWidget {
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
        auto box = QRectF(rect()).adjusted(1, 1, -1, -1);
        p.setPen(QPen(ink, 1));
        p.setBrush(fill);
        if (!image.isNull()) {
            p.drawImage(box, image);
            return;
        }
        if (type == 25 && !values.isEmpty()) {
            p.setPen(Qt::black);
            p.drawText(box.adjusted(2, 2, -2, -2), Qt::AlignHCenter | Qt::AlignTop, title);
            box.adjust(8, 24, -8, -18);
            double high = qMax(0., *std::max_element(values.cbegin(), values.cend()));
            double low = qMin(0., *std::min_element(values.cbegin(), values.cend()));
            double ratio = box.height() / qMax(0.0001, high - low), step = box.width() / values.size();
            double axis = box.top() + ratio * high;
            p.drawLine(QPointF(box.left(), axis), QPointF(box.right(), axis));
            QPolygonF series;
            for (int i = 0; i < values.size(); ++i) {
                auto x = box.left() + i * step, y = axis - values.at(i) * ratio;
                auto shade = QColor::fromHsv(i * 53 % 360, 154, 207);
                p.setPen(shade.darker());
                p.setBrush(shade);
                if (chartType >= 5) {
                    series << QPointF(x + .5 * step, y);
                    p.drawEllipse(series.last(), 2., 2.);
                } else
                    p.drawRect(QRectF(x + step * .1, axis, step * .8, y - axis).normalized());
                p.setPen(Qt::black);
                p.drawText(QRectF(x, box.bottom(), step, 18), Qt::AlignCenter, labels.value(i));
            }
            if (chartType == 5) {
                p.setPen(QPen(QColor("#285CAA"), 2));
                p.drawPolyline(series);
            }
        } else if (type == 1 || type == 9 || type == 22) {
            if (arcStart != arcEnd)
                p.drawArc(box, arcStart * 16, (arcEnd - arcStart) * 16);
            else
                p.drawEllipse(box);
        } else if (type == 12)
            p.drawLine(box.topLeft(), box.bottomRight());
        else if (type == 20)
            p.drawRoundedRect(box, radius.width(), radius.height());
        else if (type == 19 || type == 24) {
            p.translate(box.center());
            if (!flat)
                p.rotate(-35);
            box.moveCenter(QPointF());
            p.drawText(box, Qt::AlignCenter | Qt::TextWordWrap, title);
        } else if (type == 10 || type == 13 || type == 14 || type == 15 || type == 3 || type == 16) {
            int sides = type == 10 ? 8 : type == 13 ? 10 : type == 14 ? 6 : type == 15 ? 5 : 3;
            QPolygonF points;
            for (int i = 0; i < sides; ++i) {
                double rad = i * 6.283185307179586 / sides;
                double factor = (type == 10 || type == 13) && i % 2 ? .2 : .5;
                points << box.center() +
                              QPointF(std::sin(rad) * box.width(), -std::cos(rad) * box.height()) * factor;
            }
            p.drawPolygon(points);
        } else if (type == 4 || type == 5) {
            QPainterPath line(box.bottomLeft());
            if (type == 4)
                line.cubicTo(box.topLeft(), box.bottomRight(), box.topRight());
            else {
                line.lineTo(box.center());
                line.lineTo(box.topRight());
            }
            p.setBrush(Qt::NoBrush);
            p.drawPath(line);
        } else if (type == 6) {
            auto w = box.width() / 3, h = box.height() / 3;
            p.drawRect(box.adjusted(w, 0, -w, 0));
            p.drawRect(box.adjusted(0, h, 0, -h));
        } else
            p.drawRect(box);
    }

public:
    int type, arcStart = 0, arcEnd = 0, chartType = 1;
    QImage image;
    QSize radius{7, 7};
    QString title;
    QVector<double> values;
    QStringList labels;
    QColor ink{Qt::black}, fill{224, 237, 253};
    bool flat = true;
    Art(int type, QWidget *parent) : QWidget(parent), type(type) {}
};
struct Item {
    int type = 0, lock = 0, group = 0, style = 0;
    bool behind = false, selected = false;
    QString name;
    QRect rect;
    QPointer<QWidget> widget;
    QPointer<TextArea> text;
    QPointer<QTableWidget> table;
    QPointer<Art> art;
    ~Item() { delete widget.data(); }
    void resize(QRect box) {
        int x = qBound(-20000, box.left(), 20000), y = qBound(-20000, box.top(), 20000);
        rect = QRect(x, y, qBound(10, box.width(), 20000), qBound(10, box.height(), 20000));
        widget->setGeometry(deviceRect(rect));
    }
};
using ItemPtr = std::shared_ptr<Item>;
struct Paper final : QWidget {
    QSize dimensions{2100, 2970};
    QMargins margins{200, 200, 200, 200};
    QColor background{Qt::white};
    QImage image;
    int imageMode = 0;
    bool guides = false, aliases = false, hRuler = false, vRuler = false, printing = false;
    QString header, footer;
    int headAlign = 0, footAlign = 0;
    QVector<ItemPtr> items;
    ItemPtr current;
    TextArea *body = new TextArea(this);
    int number = 1;
    Paper() { arrange(); }
    QRect inner() const {
        auto area = rect().adjusted(pixels(margins.left()), pixels(margins.top()), -pixels(margins.right()),
                                    -pixels(margins.bottom()));
        return area.isValid() ? area : rect();
    }
    void arrange() {
        setFixedSize(pixels(dimensions.width()), pixels(dimensions.height()));
        body->setGeometry(inner());
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), background);
        if (!image.isNull()) {
            if (imageMode == 1)
                p.drawImage(rect(), image);
            else if (imageMode == 2)
                p.drawTiledPixmap(rect(), QPixmap::fromImage(image));
            else
                p.drawImage(rect().center() - image.rect().center(), image);
        }
        auto area = inner();
        p.setPen(Qt::black);
        auto align = [](int align) {
            return int(horizontal.value(align, Qt::AlignLeft) | Qt::AlignVCenter);
        };
        p.drawText(QRect(area.left(), 0, area.width(), area.top()), align(headAlign), header);
        p.drawText(QRect(area.left(), area.bottom(), area.width(), height() - area.bottom()),
                   align(footAlign), QString(footer).replace("{页码}", QString::number(number)));
        if (printing)
            return;
        p.setPen(QPen(QColor("#909090"), 1, Qt::DotLine));
        if (guides)
            p.drawRect(area);
        if (hRuler)
            for (int n = 0; n < dimensions.width(); n += 50)
                p.drawLine(pixels(n), 0, pixels(n), n % 100 ? 5 : 10);
        if (vRuler)
            for (int n = 0; n < dimensions.height(); n += 50)
                p.drawLine(0, pixels(n), n % 100 ? 5 : 10, pixels(n));
        for (auto &item : qAsConst(items))
            if (item->widget) {
                auto box = item->widget->geometry().adjusted(-2, -2, 1, 1);
                if (item->selected) {
                    p.setPen(QPen(QColor("#2667C7"), 1, Qt::DashLine));
                    p.drawRect(box);
                }
                if (aliases) {
                    p.setPen(QColor("#123B7F"));
                    p.drawText(box.left(), box.top() - 2, item->name);
                }
            }
    }
};
struct Page {
    QGraphicsScene scene;
    Paper *paper = new Paper;
    Page() { scene.addWidget(paper); }
};
using PagePtr = std::shared_ptr<Page>;
struct Sheet {
    QString name;
    QVector<PagePtr> pages;
    int index = 0;
};
struct Edit {
    QPointer<TextArea> editor;
    QString before, after, author;
};
struct Cell {
    ItemPtr item;
    QTableWidget *table = nullptr;
    QTableWidgetItem *cell = nullptr;
    int row = -1, col = -1;
    explicit operator bool() const { return cell != nullptr; }
};
class CellDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &option,
                          const QModelIndex &index) const override {
        auto choices = index.data(choicesRole).toString();
        if (choices.isEmpty())
            return QStyledItemDelegate::createEditor(parent, option, index);
        auto box = new QComboBox(parent);
        box->addItems(choices.split('|', Qt::SkipEmptyParts));
        box->setEditable(true);
        return box;
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override {
        if (auto box = qobject_cast<QComboBox *>(editor))
            box->setCurrentText(index.data().toString());
        else
            QStyledItemDelegate::setEditorData(editor, index);
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override {
        if (auto box = qobject_cast<QComboBox *>(editor))
            model->setData(index, box->currentText());
        else
            QStyledItemDelegate::setModelData(editor, model, index);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        QStyledItemDelegate::paint(p, option, index);
        if (index.data(lineRole).isValid()) {
            int style = index.data(lineRole).toInt();
            p->save();
            p->setPen(QPen(style ? Qt::black : Qt::white, style > 6 ? 2 : 1,
                           style == 2   ? Qt::DotLine
                           : style == 3 ? Qt::DashLine
                                        : Qt::SolidLine));
            p->drawRect(option.rect.adjusted(0, 0, -1, -1));
            p->restore();
        }
    }
};
bool validSize(int rows, int columns) {
    return rows > 0 && columns > 0 && rows <= 8192 && columns <= 512 && qint64(rows) * columns <= cellLimit;
}
QTableWidgetItem *cellAt(QTableWidget *table, int row, int col) {
    if (!table || row < 0 || col < 0 || row >= table->rowCount() || col >= table->columnCount())
        return nullptr;
    auto item = table->item(row, col);
    if (!item) {
        QSignalBlocker quiet(table);
        item = new QTableWidgetItem;
        item->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        table->setItem(row, col, item);
    }
    return item;
}

class Editor final : public QWidget {
    QGraphicsView *view = new QGraphicsView(this);
    QTabBar *tabs = new QTabBar(this);
    QComboBox *pageList = new QComboBox(this);
    QMap<QString, EventHandler> events;
    QVector<Sheet> sheets;
    int active = 0, zoom = 100, nextGroup = 0, penMode = 0;
    bool modified = false, silent = false, tracking = false, lockedFile = false;
    std::unique_ptr<QTemporaryDir> temporary;
    QString currentFile, diagnostic, appName = "办公组件", sampleText = "办公组件 Ewd";
    QFont defaultFont;
    QStringList aliases, users;
    QString user;
    QMap<QString, QStringList> menus;
    QMap<QString, int> addedColor, deletedColor;
    QVector<Edit> edits;
    int revision = -1;
    QSharedPointer<Sheet> copied;
    QPoint dragStart;
    QRect dragOrigin;
    ItemPtr dragging;
    Sheet &sheet() { return sheets[active]; }
    Paper *paper() { return sheet().pages.at(sheet().index)->paper; }
    ItemPtr current() { return paper()->current; }
    QTableWidget *grid() {
        auto item = current();
        return item ? item->table.data() : nullptr;
    }
    TextArea *area() {
        auto item = current();
        return item && item->text ? item->text.data() : paper()->body;
    }
    int sheetAt(const QString &name) const {
        for (int i = 0; i < sheets.size(); ++i)
            if (!sheets.at(i).name.compare(name, Qt::CaseInsensitive))
                return i;
        return -1;
    }
    int notify(const QString &key, QVariantList values = {}) {
        auto handler = events.value(key.toCaseFolded());
        return handler && !silent ? handler(&values) : -1;
    }
    void dirty() {
        if (!silent)
            modified = true;
    }
    bool fail(const QString &reason) {
        diagnostic = reason;
        return false;
    }
    void refresh();
    void setupText(TextArea *edit);
    void setupGrid(QTableWidget *table);
    void reset();
    PagePtr newPage();
    void choose(ItemPtr item, bool multi = false);
    ItemPtr find(const QString &name, int *index = nullptr);
    ItemPtr add(int type, QRect rect = {}, QString name = {}, int rows = 5, int cols = 6);
    Sheet duplicate(const Sheet &source);
    Cell locate(const QString &alias);
    Cell at(const QString &name, int row, int col);
    bool insertSheet(int index, QString name = {});
    bool removeSheet(int index);
    bool mergeSplit(int op, bool check);
    bool formatSelection(const QTextCharFormat &format);
    void contextMenu(QWidget *source, const QPoint &point);
    QString sheetText();
    bool load(const QString &name);
    bool save(const QString &name, bool updateFile = true);
    bool sheetFile(const QString &name, bool reading);
    bool wordFile(const QString &name, bool reading);
    bool print(int op, bool ask);
    QVariant fileCommand(int op, const QVariantList &args);
    QVariant editCommand(int op, const QVariantList &args);
    QVariant pageCommand(int op, const QVariantList &args);
    QVariant sheetCommand(int op, const QVariantList &args);
    QVariant itemCommand(int op, const QVariantList &args);
    QVariant gridCommand(int op, const QVariantList &args);
    QVariant revisionCommand(int op, const QVariantList &args);
    bool eventFilter(QObject *target, QEvent *event) override;

public:
    QMap<QString, bool> options;
    Editor(const QJsonObject &settings, QWidget *parent);
    ~Editor() override {
        silent = true;
        view->setScene(nullptr);
        sheets.clear();
    }
    void bind(const QString &event, EventHandler handler) {
        events[event.toCaseFolded()] = std::move(handler);
    }
    void configure();
    QVariant invoke(int op, const QVariantList &args = {});
};
QVariant Handle::call(int op, const QVariantList &args) {
    return editor ? editor->invoke(op, args) : QVariant();
}

bool truth(const QString &s) {
    return s == "真" || s == "1" || s.compare("true", Qt::CaseInsensitive) == 0;
}
Editor::Editor(const QJsonObject &settings, QWidget *parent) : QWidget(parent) {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    view->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    view->setBackgroundBrush(QColor("#888888"));
    view->setAcceptDrops(false);
    view->viewport()->setAcceptDrops(false);
    view->viewport()->installEventFilter(this);
    layout->addWidget(view, 1);
    auto bottom = new QHBoxLayout;
    tabs->setExpanding(false);
    tabs->setShape(QTabBar::RoundedSouth);
    bottom->addWidget(tabs, 1);
    bottom->addWidget(pageList);
    layout->addLayout(bottom);
    connect(tabs, &QTabBar::currentChanged, this, [this](int i) {
        if (i >= 0 && i < sheets.size() && active != i) {
            active = i;
            refresh();
        }
    });
    connect(tabs, &QTabBar::tabBarDoubleClicked, this, [this](int i) {
        if (i >= 0)
            sheetCommand(60, {});
    });
    tabs->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(tabs, &QWidget::customContextMenuRequested, this, [this](const QPoint &p) {
        if (!options["工作表菜单"])
            return;
        int index = tabs->tabAt(p);
        if (index >= 0)
            tabs->setCurrentIndex(index);
        QMenu menu(this);
        auto add = menu.addAction("新建工作表"), rename = menu.addAction("重命名"),
             remove = menu.addAction("删除");
        remove->setEnabled(sheets.size() > 1);
        auto action = menu.exec(tabs->mapToGlobal(p));
        if (action == add)
            sheetCommand(55, {2});
        if (action == rename)
            sheetCommand(60, {});
        if (action == remove)
            sheetCommand(63, {});
    });
    connect(pageList, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int i) {
        if (!sheets.isEmpty() && i >= 0 && i < sheet().pages.size() && sheet().index != i) {
            sheet().index = i;
            refresh();
        }
    });
    for (const auto &name : properties)
        options[name] = settings.contains(name) ? truth(settings[name].toVariant().toString()) : true;
    reset();
}
void Editor::refresh() {
    QSignalBlocker quiet(tabs), quietPages(pageList);
    while (tabs->count())
        tabs->removeTab(0);
    for (const auto &item : qAsConst(sheets))
        tabs->addTab(item.name);
    tabs->setCurrentIndex(active);
    pageList->clear();
    int i = 0;
    for (auto &page : sheet().pages) {
        page->paper->number = ++i;
        pageList->addItem("第 " + QString::number(i) + " 页");
    }
    pageList->setCurrentIndex(sheet().index);
    auto &scene = sheet().pages.at(sheet().index)->scene;
    scene.setSceneRect(QRectF(paper()->rect()).adjusted(-6, -6, 6, 6));
    view->setScene(&scene);
    view->setTransform(QTransform::fromScale(zoom * .01, zoom * .01));
    configure();
}
void Editor::configure() {
    if (sheets.isEmpty())
        return;
    auto page = paper();
    page->hRuler = options.value("水平标尺");
    page->vRuler = options.value("垂直标尺");
    page->update();
}
PagePtr Editor::newPage() {
    auto page = std::make_shared<Page>();
    setupText(page->paper->body);
    page->paper->installEventFilter(this);
    return page;
}
void Editor::reset() {
    QScopedValueRollback<bool> quiet(silent, true);
    view->setScene(nullptr);
    dragging.reset();
    sheets.clear();
    edits.clear();
    revision = -1;
    menus.clear();
    aliases.clear();
    active = 0;
    auto page = newPage();
    sheets.append({"工作表1", {page}, 0});
    modified = false;
    currentFile.clear();
    refresh();
}
void Editor::setupText(TextArea *edit) {
    edit->setFont(defaultFont);
    edit->installEventFilter(this);
    edit->viewport()->installEventFilter(this);
    connect(edit, &QTextEdit::textChanged, this, [this, edit] {
        auto after = edit->toPlainText(), before = edit->property("_oa_previous").toString();
        edit->setProperty("_oa_previous", after);
        if (silent)
            return;
        if (tracking && before != after && after.size() < 262144 && before.size() < 262144) {
            if (edits.size() >= 64)
                edits.removeFirst();
            edits.append({edit, before, after, user});
            revision = edits.size() - 1;
        }
        dirty();
        if (options["文本框自动增高"] && !sheets.isEmpty()) {
            auto item = current();
            if (item && item->text == edit && !item->lock) {
                auto box = item->rect;
                auto height = units(qCeil(edit->document()->size().height()) + 2);
                if (height > box.height()) {
                    box.setHeight(height);
                    item->resize(box);
                }
            }
        }
    });
    connect(edit, &QTextEdit::currentCharFormatChanged, this, [this, edit](const QTextCharFormat &format) {
        QFont font = format.font().resolve(edit->font());
        if (edit->property("_oa_font").toString() != font.family()) {
            edit->setProperty("_oa_font", font.family());
            notify("字体被改变", {font.family()});
        }
        if (edit->property("_oa_size").toInt() != font.pointSize()) {
            edit->setProperty("_oa_size", font.pointSize());
            notify("字号被改变", {font.pointSize()});
        }
    });
}
void Editor::setupGrid(QTableWidget *table) {
    table->setItemDelegate(new CellDelegate(table));
    table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table->setAcceptDrops(false);
    table->setWordWrap(true);
    table->horizontalHeader()->setDefaultSectionSize(pixels(200));
    table->verticalHeader()->setDefaultSectionSize(pixels(80));
    table->setCurrentCell(0, 0);
    table->installEventFilter(this);
    table->viewport()->installEventFilter(this);
    auto event = [this, table](const QString &key, int row, int col) {
        auto cell = cellAt(table, row, col);
        if (cell)
            notify(key, {cell->data(aliasRole).toString(), cell->text()});
    };
    connect(table, &QTableWidget::cellClicked, this, [this, table, event](int row, int col) {
        if (penMode) {
            auto cell = cellAt(table, row, col);
            if (cell)
                cell->setData(lineRole, penMode == 1 ? 1 : 0);
        }
        event("单元格被单击", row, col);
    });
    connect(table, &QTableWidget::cellDoubleClicked, this,
            [event](int row, int col) { event("单元格开始编辑", row, col); });
    connect(table, &QTableWidget::itemChanged, this, [this](QTableWidgetItem *) { dirty(); });
    connect(table->itemDelegate(), &QAbstractItemDelegate::commitData, this, [table, event](QWidget *) {
        event("单元格结束编辑", table->currentRow(), table->currentColumn());
    });
}
void Editor::choose(ItemPtr item, bool multi) {
    auto page = paper();
    for (auto &other : page->items) {
        if (!multi)
            other->selected = false;
        if (item && (other == item || (item->group && item->group == other->group)))
            other->selected = true;
    }
    page->current = item;
    if (item && item->widget)
        item->widget->setFocus();
    else
        page->body->setFocus();
    page->update();
}
ItemPtr Editor::find(const QString &name, int *index) {
    if (index)
        *index = sheet().index;
    if (name.isEmpty())
        return current();
    for (int i = 0; i < sheet().pages.size(); ++i) {
        for (auto &item : sheet().pages.at(i)->paper->items) {
            if (item->name.compare(name, Qt::CaseInsensitive))
                continue;
            if (index)
                *index = i;
            return item;
        }
    }
    return {};
}
ItemPtr Editor::add(int type, QRect rect, QString name, int rows, int cols) {
    auto page = paper();
    if (objectNames.value(type).isEmpty() || page->items.size() >= objectLimit || !validSize(rows, cols)) {
        fail("不支持该对象类型或对象数量、表格大小超限");
        return {};
    }
    if (name.isEmpty()) {
        int i = 0;
        do {
            name = objectNames.at(type) + QString::number(++i);
        } while (find(name));
    } else if (find(name)) {
        fail("对象名称重复");
        return {};
    }
    auto item = std::make_shared<Item>();
    item->type = type;
    item->name = name;
    if (!rect.isValid()) {
        int offset = page->items.size() % 12 * 45;
        rect = {page->margins.left() + offset, page->margins.top() + offset,
                type == 21   ? qMin(1700, cols * 200 + 100)
                : type == 23 ? 700
                             : 500,
                type == 21   ? qMin(2000, rows * 80 + 80)
                : type == 23 ? 180
                             : 350};
    }
    if (type == 23) {
        item->text = new TextArea(page);
        item->widget = item->text;
        setupText(item->text);
        item->text->setFrameStyle(QFrame::Box | QFrame::Plain);
    } else if (type == 21) {
        item->table = new QTableWidget(rows, cols, page);
        item->widget = item->table;
        setupGrid(item->table);
    } else if (type == 0) {
        auto button = new QPushButton(name, page);
        item->widget = button;
        button->installEventFilter(this);
        connect(button, &QPushButton::clicked, this,
                [this, button] { notify("按钮对象被单击", {button->objectName()}); });
    } else {
        item->art = new Art(type, page);
        item->widget = item->art;
        item->widget->installEventFilter(this);
        if (type == 24)
            item->art->ink = QColor("#C0C0C0");
    }
    item->widget->setObjectName(name);
    page->items.append(item);
    item->resize(rect);
    item->widget->show();
    choose(item);
    dirty();
    return item;
}
Cell Editor::at(const QString &name, int row, int col) {
    auto item = find(name);
    if (!item || !item->table || row < 1 || col < 1)
        return {};
    return {item, item->table, cellAt(item->table, row - 1, col - 1), row - 1, col - 1};
}
Cell Editor::locate(const QString &alias) {
    if (alias.isEmpty()) {
        auto table = grid();
        if (!table)
            return {};
        return at({}, table->currentRow() + 1, table->currentColumn() + 1);
    }
    for (const auto &page : sheet().pages)
        for (const auto &item : page->paper->items)
            if (auto table = item->table.data()) {
                for (int r = 0; r < table->rowCount(); ++r)
                    for (int c = 0; c < table->columnCount(); ++c) {
                        auto entry = table->item(r, c);
                        if (entry && !alias.compare(entry->data(aliasRole).toString(), Qt::CaseInsensitive))
                            return {item, table, entry, r, c};
                    }
            }
    return {};
}
void Editor::contextMenu(QWidget *source, const QPoint &point) {
    if (!options["右键菜单"])
        return;
    notify("右键菜单被弹出");
    QMenu menu(this);
    auto cut = menu.addAction("剪切"), copy = menu.addAction("复制"), paste = menu.addAction("粘贴");
    menu.addSeparator();
    auto select = menu.addAction("全选"), undo = menu.addAction("撤消");
    auto item = current();
    auto key = item ? item->name : QString();
    if (auto entry = locate({}); entry)
        key = entry.cell->data(aliasRole).toString();
    if (!menus.value(key).isEmpty())
        menu.addSeparator();
    for (const auto &label : menus.value(key))
        menu.addAction(label);
    auto choice = menu.exec(source->mapToGlobal(point));
    if (!choice)
        return;
    if (choice == cut)
        editCommand(21, {});
    else if (choice == copy)
        editCommand(19, {});
    else if (choice == paste)
        editCommand(20, {});
    else if (choice == select)
        editCommand(120, {});
    else if (choice == undo)
        editCommand(22, {});
    else
        notify("自定义右键菜单项被单击", {choice->text()});
}
bool Editor::eventFilter(QObject *target, QEvent *event) {
    auto source = qobject_cast<QWidget *>(target);
    if (!source || silent || sheets.isEmpty())
        return false;
    auto kind = event->type();
    if (kind == QEvent::ContextMenu) {
        contextMenu(source, static_cast<QContextMenuEvent *>(event)->pos());
        return true;
    }
    if (source == view->viewport())
        return false;
    if (kind == QEvent::KeyPress) {
        auto key = static_cast<QKeyEvent *>(event);
        notify("组件按下某键", {virtualKey(key->key()), bool(key->modifiers() & Qt::ControlModifier)});
        return false;
    }
    if (kind == QEvent::MouseMove && dragging) {
        auto mouse = static_cast<QMouseEvent *>(event);
        auto delta = mouse->globalPos() - dragStart;
        dragging->resize(dragOrigin.translated(qRound(units(delta.x()) * 100. / zoom),
                                               qRound(units(delta.y()) * 100. / zoom)));
        dirty();
        paper()->update();
        return true;
    }
    if (kind != QEvent::MouseButtonPress && kind != QEvent::MouseButtonRelease &&
        kind != QEvent::MouseButtonDblClick)
        return false;
    auto mouse = static_cast<QMouseEvent *>(event);
    if (kind == QEvent::MouseButtonPress) {
        ItemPtr item;
        for (const auto &other : paper()->items)
            if (other->widget == source || other->widget == source->parentWidget()) {
                item = other;
                break;
            }
        choose(item, mouse->modifiers() & Qt::ShiftModifier);
        if (mouse->button() == Qt::LeftButton) {
            notify("组件鼠标左键被按下");
            if (item && !item->lock && (item->art || (mouse->modifiers() & Qt::AltModifier))) {
                dragging = item;
                dragOrigin = item->rect;
                dragStart = mouse->globalPos();
                return true;
            }
        }
    } else if (kind == QEvent::MouseButtonRelease && mouse->button() == Qt::LeftButton) {
        dragging.reset();
        notify("组件鼠标左键被放开");
    } else if (kind == QEvent::MouseButtonDblClick)
        notify("组件被双击");
    return false;
}

QVariant Editor::pageCommand(int op, const QVariantList &a) {
    auto p = paper();
    auto size = p->dimensions;
    auto m = p->margins;
    auto n = arg(a, 0);
    auto valid = [&] {
        return n >= 1 && n <= sheet().pages.size();
    };
    switch (op) {
        case 27:
            return QVariantList{size.width(), size.height()};
        case 28: {
            int height = arg(a, 1);
            if (n == -1) {
                static const QMap<int, QSize> paperSizes{
                    {1, {2159, 2794}},  {5, {2159, 3556}},  {8, {2970, 4200}}, {9, {2100, 2970}},
                    {11, {1480, 2100}}, {12, {2500, 3530}}, {13, {1760, 2500}}};
                if (!paperSizes.contains(height))
                    return fail("不支持该纸张类型");
                size = paperSizes.value(height);
            } else {
                if (a.value(0).isValid())
                    size.setWidth(n);
                if (a.value(1).isValid())
                    size.setHeight(height);
            }
            if (size.width() < 100 || size.height() < 100 || size.width() > 15000 || size.height() > 15000)
                return fail("页面宽高须在 10 到 1500 毫米之间");
            p->dimensions = size;
            break;
        }
        case 29:
            return QVariantList{m.left(), m.top(), m.right(), m.bottom()};
        case 30: {
            auto values = a.value(0).toList();
            if (values.size() != 4)
                return false;
            for (auto value : values)
                if (value.toInt() < 0 || value.toInt() > 15000)
                    return fail("页边距无效");
            if (arg(values, 0) + arg(values, 2) >= size.width() ||
                arg(values, 1) + arg(values, 3) >= size.height())
                return fail("页边距超过纸张大小");
            p->margins = {arg(values, 0), arg(values, 1), arg(values, 2), arg(values, 3)};
            break;
        }
        case 31:
            return size.width() <= size.height();
        case 32:
            if ((size.width() <= size.height()) != bool(n))
                p->dimensions.transpose();
            break;
        case 33:
            p->guides = n != 0;
            p->update();
            return true;
        case 34:
        case 35: {
            auto &value = op == 34 ? p->header : p->footer;
            bool ok = false;
            auto result = QInputDialog::getText(this, appName, op == 34 ? "页眉" : "页脚",
                                                QLineEdit::Normal, value, &ok);
            if (!ok)
                return false;
            value = result;
            break;
        }
        case 36:
            return p->header;
        case 37:
            p->header = string(a);
            p->headAlign = arg(a, 1);
            break;
        case 38:
            return p->footer;
        case 39:
            p->footer = string(a);
            p->footAlign = arg(a, 1);
            break;
        case 40:
            p->header.clear();
            break;
        case 41:
            p->footer.clear();
            break;
        case 42: {
            if (sheet().pages.size() >= pageLimit)
                return fail("当前工作表页数超限");
            auto page = newPage();
            page->paper->dimensions = size;
            page->paper->margins = m;
            page->paper->header = p->header;
            page->paper->footer = p->footer;
            page->paper->arrange();
            sheet().pages.append(page);
            sheet().index = sheet().pages.size() - 1;
            break;
        }
        case 43:
        case 121: {
            if (sheet().pages.size() <= 1)
                return false;
            auto index = op == 43 ? sheet().pages.size() - 1 : sheet().index;
            auto last = sheet().pages.at(index)->paper;
            if (op == 43 && (!last->body->document()->isEmpty() || !last->items.isEmpty()))
                return false;
            view->setScene(nullptr);
            sheet().pages.removeAt(index);
            sheet().index = qMin(sheet().index, sheet().pages.size() - 1);
            p = paper();
            break;
        }
        case 44:
            return sheet().pages.size() > 1;
        case 45:
            return sheet().pages.size();
        case 46:
        case 47: {
            if (!valid())
                return fail("页码从 1 开始");
            sheet().index = n - 1;
            refresh();
            if (op == 46)
                return true;
            int box = arg(a, 1), row = arg(a, 2), column = arg(a, 3);
            if (box < 1 || row < 1 || column < 1)
                return fail("光标位置从 1 开始");
            choose({});
            for (auto &item : paper()->items)
                if (item->text && --box == 1) {
                    choose(item);
                    break;
                }
            if (box > 1)
                return false;
            auto block = area()->document()->findBlockByNumber(row - 1);
            if (!block.isValid())
                return false;
            QTextCursor cursor(block);
            cursor.setPosition(block.position() + qMin(column - 1, block.length() - 1));
            area()->setTextCursor(cursor);
            return true;
        }
        case 48:
            p->background = color(n);
            break;
        case 49: {
            auto image = office::raster(office::picture(path(a)));
            if (image.isNull() && !path(a).isEmpty())
                return fail("仅支持本地图片");
            p->image = std::move(image);
            p->imageMode = arg(a, 1);
            break;
        }
        case 50: {
            int index = arg(a, 1), scale = arg(a, 2);
            if (index < 1 || index > sheet().pages.size() || scale < 1 || scale > 1000)
                return false;
            auto page = sheet().pages.at(index - 1)->paper;
            auto size = page->size() * (scale * .01);
            if (qint64(size.width()) * size.height() > 16000000)
                return fail("页面图像过大");
            QImage frame(size, QImage::Format_RGB32);
            frame.fill(Qt::white);
            QScopedValueRollback<bool> quiet(page->printing, true);
            QPainter paint(&frame);
            paint.scale(scale * .01, scale * .01);
            page->render(&paint);
            paint.end();
            if (arg(a, 3))
                frame = frame.mirrored(true, false);
            QBuffer bytes;
            return bytes.open(QIODevice::WriteOnly) &&
                   frame.save(&bytes, extension(path(a)) == "png" ? "PNG" : "BMP") &&
                   office::saveLocal(path(a), bytes.data());
        }
        case 51: {
            QPrinter printer;
            printer.setPageSize(QPageSize(QSizeF(size) / 10., QPageSize::Millimeter));
            QPageSetupDialog dialog(&printer, this);
            if (dialog.exec() != QDialog::Accepted)
                return false;
            auto layout = printer.pageLayout();
            p->dimensions = (layout.fullRect(QPageLayout::Millimeter).size() * 10.).toSize();
            p->margins = (layout.margins(QPageLayout::Millimeter) * 10.).toMargins();
            break;
        }
        default:
            return false;
    }
    p->arrange();
    refresh();
    dirty();
    return true;
}
bool Editor::insertSheet(int index, QString name) {
    if (index < 0 || index > sheets.size() || sheets.size() >= pageLimit || name.size() > 255)
        return false;
    if (name.isEmpty()) {
        int n = 0;
        do {
            name = "工作表" + QString::number(++n);
        } while (sheetAt(name) >= 0);
    } else if (sheetAt(name) >= 0)
        return false;
    sheets.insert(index, Sheet{name, {newPage()}, 0});
    active = index;
    refresh();
    dirty();
    return true;
}
bool Editor::removeSheet(int index) {
    if (index < 0 || index >= sheets.size() || sheets.size() <= 1)
        return false;
    view->setScene(nullptr);
    sheets.removeAt(index);
    active = qMin(active - int(index < active), sheets.size() - 1);
    refresh();
    dirty();
    return true;
}
QString Editor::sheetText() {
    QStringList lines;
    for (const auto &page : sheet().pages) {
        auto p = page->paper;
        if (!p->body->document()->isEmpty())
            lines << p->body->toPlainText();
        for (const auto &item : p->items) {
            if (item->text)
                lines << item->text->toPlainText();
            if (auto table = item->table.data())
                for (int r = 0; r < table->rowCount(); ++r) {
                    QStringList row;
                    for (int c = 0; c < table->columnCount(); ++c) {
                        auto cell = table->item(r, c);
                        row << (cell ? cell->text() : QString());
                    }
                    lines << row.join('\t');
                }
        }
    }
    return lines.join('\n');
}
Sheet Editor::duplicate(const Sheet &source) {
    QScopedValueRollback<bool> quiet(silent, true);
    int index = active;
    Sheet original = source;
    sheets.append(Sheet{original.name, {}, 0});
    active = sheets.size() - 1;
    for (const auto &page : original.pages) {
        auto old = page->paper;
        sheet().pages.append(newPage());
        sheet().index = sheet().pages.size() - 1;
        auto p = paper();
        p->dimensions = old->dimensions;
        p->margins = old->margins;
        p->header = old->header;
        p->footer = old->footer;
        p->headAlign = old->headAlign;
        p->footAlign = old->footAlign;
        p->image = old->image;
        p->imageMode = old->imageMode;
        p->background = old->background;
        p->body->setDocument(old->body->document()->clone(p->body));
        p->arrange();
        for (auto &entry : old->items) {
            auto table = entry->table;
            auto item = add(entry->type, entry->rect, entry->name, table ? table->rowCount() : 1,
                            table ? table->columnCount() : 1);
            if (!item)
                continue;
            item->lock = entry->lock;
            item->style = entry->style;
            if (item->text)
                item->text->setDocument(entry->text->document()->clone(item->text));
            if (table) {
                for (int r = 0; r < table->rowCount(); ++r) {
                    item->table->setRowHeight(r, table->rowHeight(r));
                    for (int c = 0; c < table->columnCount(); ++c) {
                        if (!r)
                            item->table->setColumnWidth(c, table->columnWidth(c));
                        if (auto cell = table->item(r, c))
                            item->table->setItem(r, c, cell->clone());
                    }
                }
            }
            if (item->art) {
                item->art->image = entry->art->image;
                item->art->values = entry->art->values;
                item->art->labels = entry->art->labels;
                item->art->chartType = entry->art->chartType;
                item->art->title = entry->art->title;
                item->art->ink = entry->art->ink;
                item->art->setFont(entry->art->font());
                item->art->flat = entry->art->flat;
            }
        }
    }
    sheet().index = original.index;
    auto result = sheets.takeLast();
    active = index;
    return result;
}
QVariant Editor::sheetCommand(int op, const QVariantList &a) {
    int pos = arg(a, 0);
    auto key = string(a);
    auto destination = [&] {
        return pos == 1 ? active : pos == 2 ? active + 1 : sheets.size();
    };
    switch (op) {
        case 54:
            return pos > 0 && !string(a, 1).isEmpty() && insertSheet(pos - 1, string(a, 1));
        case 55:
            return insertSheet(destination());
        case 56:
            return removeSheet(sheetAt(key));
        case 57:
        case 60: {
            int i = op == 60 ? active : sheetAt(key);
            if (i < 0)
                return false;
            QString name = op == 60 ? QInputDialog::getText(this, appName, "工作表名称", QLineEdit::Normal,
                                                            sheet().name)
                                    : string(a, 1);
            if (name.isEmpty() || name.size() > 255 || (sheetAt(name) != i && sheetAt(name) >= 0))
                return false;
            sheets[i].name = name;
            refresh();
            dirty();
            return true;
        }
        case 58:
            return sheet().name;
        case 59:
            if (sheetAt(key) < 0)
                return false;
            active = sheetAt(key);
            refresh();
            return true;
        case 61:
            return sheetText();
        case 62:
            for (auto &page : sheet().pages) {
                page->paper->body->clear();
                for (auto &item : page->paper->items) {
                    if (item->text)
                        item->text->clear();
                    if (item->table)
                        item->table->clearContents();
                }
            }
            dirty();
            return true;
        case 63:
            return removeSheet(active);
        case 64:
            copied = QSharedPointer<Sheet>::create(duplicate(sheet()));
            return true;
        case 65: {
            if (!copied || sheets.size() >= pageLimit)
                return false;
            auto result = duplicate(*copied);
            int n = 1;
            while (sheetAt(result.name) >= 0)
                result.name = copied->name + " (" + QString::number(++n) + ")";
            int index = destination();
            sheets.insert(index, result);
            active = index;
            refresh();
            dirty();
            return true;
        }
        case 67:
            return sheets.size();
        case 68:
            return sheetAt(key) + 1;
        case 69:
            return pos > 0 && pos <= sheets.size() ? sheets.at(pos - 1).name : QString();
        case 215:
            return sheetText().size();
        default:
            return false;
    }
}

QVariant Editor::itemCommand(int op, const QVariantList &a) {
    auto page = paper();
    auto cur = current();
    auto name = string(a);
    auto n = arg(a, 0), m = arg(a, 1);
    if (op == 286)
        return bool(add(21, {}, string(a, 2), n, m));
    if (op == 24) {
        if (n == 21 && isVisible() && QApplication::activeWindow() == window()) {
            QDialog dialog(this);
            dialog.setWindowTitle("定制表格");
            auto form = new QFormLayout(&dialog);
            auto input = [&](QString label, int value, int limit) {
                auto control = new QSpinBox(&dialog);
                control->setRange(1, limit);
                control->setValue(value);
                form->addRow(label, control);
                return control;
            };
            auto rows = input("行数", 5, 8192), cols = input("列数", 6, 512);
            auto height = input("行高（毫米）", 8, 500), width = input("列宽（毫米）", 20, 500);
            auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
            form->addRow(buttons);
            connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted)
                return false;
            auto table = add(21, {}, {}, rows->value(), cols->value());
            if (!table)
                return false;
            table->table->horizontalHeader()->setDefaultSectionSize(pixels(width->value() * 10));
            table->table->verticalHeader()->setDefaultSectionSize(pixels(height->value() * 10));
            return true;
        }
        if (n == 11) {
            auto image =
                QFileDialog::getOpenFileName(this, appName, {}, "图片 (*.png *.jpg *.jpeg *.bmp *.gif)");
            return !image.isEmpty() && itemCommand(254, {200, 200, 1200, 850, image}).toBool();
        }
        if (n == 25)
            return itemCommand(255, {200, 200, "", "", 0, "", 1, ""});
        return bool(add(n));
    }
    if (op >= 80 && op <= 111) {
        int action = op >= 96 ? op - 16 : op;
        QVector<ItemPtr> selection;
        for (auto &item : page->items)
            if (item->selected && !item->lock)
                selection << item;
        int index = page->items.indexOf(cur);
        bool possible = cur && !cur->lock;
        if (action == 80)
            possible = possible && !cur->behind;
        else if (action >= 87 && action <= 90)
            possible = possible && (action % 2 ? index + 1 < page->items.size() : index > 0);
        else
            possible = possible && selection.size() >= (action >= 94 ? 3 : 2);
        if (op < 96 || !possible)
            return possible;
        if (action == 80) {
            cur->widget->stackUnder(page->body);
            cur->behind = true;
        } else if (action >= 87 && action <= 90) {
            int target = action == 87   ? page->items.size() - 1
                         : action == 88 ? 0
                         : action == 89 ? index + 1
                                        : index - 1;
            page->items.move(index, target);
            cur->behind = false;
            for (auto &item : page->items)
                if (!item->behind)
                    item->widget->raise();
        } else {
            auto anchor = cur->rect;
            bool byX = action == 94;
            if (action >= 94)
                std::sort(selection.begin(), selection.end(), [byX](const ItemPtr &x, const ItemPtr &y) {
                    return byX ? x->rect.left() < y->rect.left() : x->rect.top() < y->rect.top();
                });
            auto start = selection.first()->rect.center(), end = selection.last()->rect.center();
            for (int i = 0; i < selection.size(); ++i) {
                auto rect = selection.at(i)->rect;
                switch (action) {
                    case 81:
                        rect.moveTop(anchor.top());
                        break;
                    case 82:
                        rect.moveBottom(anchor.bottom());
                        break;
                    case 83:
                        rect.moveLeft(anchor.left());
                        break;
                    case 84:
                        rect.moveRight(anchor.right());
                        break;
                    case 85:
                        rect.moveCenter({anchor.center().x(), rect.center().y()});
                        break;
                    case 86:
                        rect.moveCenter({rect.center().x(), anchor.center().y()});
                        break;
                    case 91:
                        rect.setWidth(anchor.width());
                        break;
                    case 92:
                        rect.setHeight(anchor.height());
                        break;
                    case 93:
                        rect.setSize(anchor.size());
                        break;
                    case 94:
                        rect.moveCenter({start.x() + (end.x() - start.x()) * i / (selection.size() - 1),
                                         rect.center().y()});
                        break;
                    case 95:
                        rect.moveCenter({rect.center().x(),
                                         start.y() + (end.y() - start.y()) * i / (selection.size() - 1)});
                        break;
                }
                selection.at(i)->resize(rect);
            }
        }
        page->update();
        dirty();
        return true;
    }
    if (op >= 127 && op <= 134) {
        ItemPtr watermark;
        for (auto &item : page->items)
            if (item->type == 24) {
                watermark = item;
                break;
            }
        if (!watermark && !(op % 2))
            watermark = add(24, {400, 1100, 1200, 600});
        if (!watermark)
            return op == 131 ? QVariant(true) : QVariant();
        auto art = watermark->art;
        switch (op) {
            case 127:
                return bgr(art->ink);
            case 128:
                art->ink = color(n);
                break;
            case 129:
                return fontData(art->font());
            case 130:
                art->setFont(logFont(a.value(0).toByteArray(), font()));
                break;
            case 131:
                return art->flat;
            case 132:
                art->flat = n != 0;
                break;
            case 133:
                return art->title;
            case 134:
                art->title = name;
                break;
        }
        art->update();
        dirty();
        return true;
    }
    if ((op >= 250 && op <= 254) || op == 280) {
        int type = op == 250 ? 1 : op == 251 ? 9 : op == 252 ? 20 : op == 253 ? 12 : op == 254 ? 11 : 17;
        auto limited = [&](int i) {
            return qBound(-20000, arg(a, i), 20000);
        };
        auto left = limited(0), top = limited(1), x = limited(2), y = limited(3);
        auto rect = QRect(QPoint(left, top), QPoint(x, y)).normalized();
        rect.setSize(QSize(qMax(10, qAbs(x - left)), qMax(10, qAbs(y - top))));
        if (op == 250) {
            int r = qMax(5, x);
            rect = QRect(left - r, top - r, 2 * r, 2 * r);
        }
        QImage image;
        if (op == 254) {
            image = office::raster(office::picture(path(a, 4)));
            if (image.isNull())
                return fail("无法读取本地图片");
        }
        auto item = add(type, rect);
        if (!item)
            return false;
        item->art->image = image;
        if (op == 250) {
            item->art->arcStart = arg(a, 3) % 360;
            item->art->arcEnd = arg(a, 4) % 360;
        }
        if (op == 252)
            item->art->radius = {pixels(limited(4)), pixels(limited(5))};
        return true;
    }
    if (op == 255) {
        QVector<double> data;
        QStringList labels;
        if (auto table = grid()) {
            for (auto *cell : table->selectedItems()) {
                bool ok = false;
                auto n = cell->text().toDouble(&ok);
                if (!ok || !std::isfinite(n) || qAbs(n) > 1.e100)
                    continue;
                data << n;
                labels << cellName(cell->row(), cell->column());
                if (data.size() == 512)
                    break;
            }
        }
        if (data.isEmpty())
            return fail("请先选择包含数值的单元格");
        auto chart = add(25, {qBound(-20000, n, 20000), qBound(-20000, m, 20000), 1000, 600});
        if (!chart)
            return false;
        chart->art->title = string(a, 5);
        chart->art->values = data;
        chart->art->labels = labels;
        chart->art->chartType = arg(a, 6);
        return true;
    }
    int pageIndex = sheet().index;
    auto item = find(name, &pageIndex);
    switch (op) {
        case 71: {
            auto next = string(a, 1);
            if (!item || item->lock || next.isEmpty() || next.size() > 255 || find(next))
                return false;
            if (menus.contains(item->name))
                menus[next] = menus.take(item->name);
            item->name = next;
            item->widget->setObjectName(next);
            break;
        }
        case 72:
            return cur ? cur->type : 0;
        case 73:
            return cur ? cur->name : QString();
        case 74:
        case 76: {
            auto rect = item ? item->rect : QRect();
            return op == 74 ? QVariantList{rect.width(), rect.height()} : QVariantList{rect.x(), rect.y()};
        }
        case 75:
        case 77: {
            if (!item || item->lock)
                return false;
            auto box = item->rect;
            if (op == 75) {
                if (a.value(1).isValid())
                    box.setWidth(qBound(10, m, 20000));
                if (a.value(2).isValid())
                    box.setHeight(qBound(10, arg(a, 2), 20000));
            } else {
                if (a.value(1).isValid())
                    box.moveLeft(qBound(-20000, m, 20000));
                if (a.value(2).isValid())
                    box.moveTop(qBound(-20000, arg(a, 2), 20000));
            }
            item->resize(box);
            break;
        }
        case 78:
            page->aliases = n != 0;
            page->update();
            return true;
        case 79:
            return page->aliases;
        case 113:
            return std::count_if(page->items.begin(), page->items.end(),
                                 [](auto &i) { return i->selected; }) > 1;
        case 114:
            return cur && cur->group;
        case 115:
            return cur && !cur->lock;
        case 116:
        case 117: {
            if (!itemCommand(op - 3, {}).toBool())
                return false;
            int group = op == 116 ? ++nextGroup : 0;
            for (auto &part : page->items)
                if (part->selected)
                    part->group = group;
            break;
        }
        case 118:
        case 119:
        case 126: {
            auto subject = op == 118 ? item : cur;
            if (!subject || subject->lock == 3)
                return false;
            subject->lock = op == 126 ? 3 : op == 119 ? int(n != 0) : qBound(0, m, 2);
            subject->widget->setEnabled(subject->lock < 2);
            break;
        }
        case 122:
            if (!item)
                return false;
            if (pageIndex != sheet().index) {
                sheet().index = pageIndex;
                refresh();
            }
            choose(item);
            return true;
        case 123: {
            if (!cur || cur->lock)
                return false;
            auto title = QInputDialog::getText(this, appName, "对象名称", QLineEdit::Normal, cur->name);
            return itemCommand(71, {cur->name, title});
        }
        case 125:
            choose({});
            return true;
        case 135:
            return item ? pageIndex + 1 : 0;
        case 136:
            return item && item->text ? item->text->toPlainText() : QString();
        case 137:
            if (!item || !item->text || item->lock >= 2)
                return false;
            item->text->setPlainText(string(a, 1).left(textLimit));
            break;
        case 236:
            if (menus.value(name).size() >= 256)
                return false;
            menus[name].append(string(a, 1));
            break;
        case 237:
            if (m < 1 || m > menus.value(name).size())
                return false;
            menus[name].removeAt(m - 1);
            break;
        case 238:
            return menus.value(name).size();
        case 256:
            if (!item || item->type != 25)
                return false;
            item->art->chartType = m;
            item->art->update();
            break;
        default:
            return false;
    }
    page->update();
    dirty();
    return true;
}

bool Editor::mergeSplit(int op, bool check) {
    auto item = current();
    if (!item || !item->table || item->lock)
        return false;
    auto table = item->table;
    int rows = table->rowCount(), cols = table->columnCount();
    int r = table->currentRow(), c = table->currentColumn();
    if (op == 149 || op == 150) {
        bool across = op == 149;
        int row = across ? r : 0, col = across ? 0 : c;
        if ((across ? r : c) < 1)
            return false;
        if (check)
            return true;
        auto box = item->rect;
        if (across)
            box.translate(0, box.height());
        else
            box.translate(box.width(), 0);
        auto next = add(21, box, {}, rows - row, cols - col);
        if (!next)
            return false;
        for (int i = row; i < rows; ++i)
            for (int j = col; j < cols; ++j)
                if (auto entry = table->takeItem(i, j))
                    next->table->setItem(i - row, j - col, entry);
        if (across)
            table->setRowCount(row);
        else
            table->setColumnCount(col);
        return true;
    }
    ItemPtr other;
    for (const auto &candidate : paper()->items)
        if (candidate != item && candidate->selected && candidate->table && !candidate->lock) {
            if (other)
                return false;
            other = candidate;
        }
    if (!other)
        return false;
    auto extra = other->table;
    bool across = op == 151;
    int height = across ? qMax(rows, extra->rowCount()) : rows + extra->rowCount();
    int width = across ? cols + extra->columnCount() : qMax(cols, extra->columnCount());
    if (!validSize(height, width))
        return false;
    if (check)
        return true;
    table->setRowCount(height);
    table->setColumnCount(width);
    for (int i = 0; i < extra->rowCount(); ++i)
        for (int j = 0; j < extra->columnCount(); ++j)
            if (auto entry = extra->takeItem(i, j))
                table->setItem(i + (across ? 0 : rows), j + (across ? cols : 0), entry);
    paper()->items.removeOne(other);
    dirty();
    return true;
}
QVariant Editor::gridCommand(int op, const QVariantList &a) {
    auto name = string(a);
    int n = arg(a, 0), m = arg(a, 1), k = arg(a, 2);
    auto table = grid();
    if (op == 139)
        return table != nullptr;
    if (op == 279)
        return current() && current()->lock != 0;
    if (op == 175) {
        aliases.append(name.split('|', Qt::SkipEmptyParts));
        aliases.removeDuplicates();
        return true;
    }
    if (op == 176) {
        aliases.clear();
        return true;
    }
    if (op == 144) {
        auto entry = locate(name);
        return entry ? entry.item->name : QString();
    }
    if (op == 140 || op == 141 || op == 142 || op == 143 || op == 174 || op == 202 || op == 203) {
        auto item = find(name);
        if (!item || !item->table)
            return op == 142 ? -1 : 0;
        table = item->table;
        if (op == 140)
            return table->rowCount();
        if (op == 141)
            return table->columnCount();
        if (op == 142)
            return item->style;
        if (op == 202 || op == 203) {
            if (m < 1 || m > (op == 202 ? table->rowCount() : table->columnCount()) || k < 1 || k > 20000)
                return false;
            if (op == 202)
                table->setRowHeight(m - 1, pixels(k));
            else
                table->setColumnWidth(m - 1, pixels(k));
        } else {
            if (op == 174) {
                bool ok = false;
                m = QInputDialog::getInt(this, appName, "外观格式", item->style, 0, 35, 1, &ok);
                if (!ok)
                    return false;
            }
            if (m < 0 || m > 35)
                return false;
            item->style = m;
            auto colors = table->palette();
            colors.setColor(QPalette::AlternateBase, QColor::fromHsv(m * 39 % 360, 34, 248));
            table->setPalette(colors);
            table->setAlternatingRowColors(m != 0);
            table->setGridStyle(m % 4 == 3 ? Qt::DotLine : Qt::SolidLine);
        }
        dirty();
        return true;
    }
    if (op == 186 || op == 239 || op == 241 || op == 283 || op == 284) {
        auto entry = at(name, m, k);
        if (!entry)
            return op == 186 || op == 239 ? QVariant(QString()) : QVariant(false);
        if (op == 186)
            return entry.cell->data(aliasRole).toString();
        if (op == 239)
            return entry.cell->text();
        if (op == 241) {
            itemCommand(122, {name});
            entry.table->setCurrentCell(entry.row, entry.col);
            return true;
        }
        if (op == 283) {
            auto alias = string(a, 3);
            auto prev = locate(alias);
            if (!alias.isEmpty() && (alias.size() > 255 || (prev && prev.cell != entry.cell)))
                return false;
            entry.cell->setData(aliasRole, alias);
        } else
            entry.cell->setText(string(a, 3).left(32767));
        return true;
    }
    if ((op >= 177 && op <= 201 && op != 184) || op == 240) {
        auto entry = locate(op == 187 || op == 188 || op == 197 || op == 199 ? QString() : name);
        if (!entry)
            return {};
        auto cell = entry.cell;
        switch (op) {
            case 177:
                return entry.row + 1;
            case 178:
                return entry.col + 1;
            case 179:
                return cell->background().style() == Qt::NoBrush ? 16777215
                                                                 : bgr(cell->background().color());
            case 180:
                return cell->text().toDouble();
            case 181:
                return cell->text();
            case 182:
                return cell->toolTip();
            case 183:
                return vertical.indexOf(Qt::Alignment(cell->textAlignment() & Qt::AlignVertical_Mask));
            case 185:
                return cell->data(choicesRole).toString();
            case 187: {
                bool ok = false;
                auto note = QInputDialog::getMultiLineText(this, appName, "批注", cell->toolTip(), &ok);
                if (!ok)
                    return false;
                cell->setToolTip(note);
                break;
            }
            case 188:
                cell->setData(lineRole, qBound(0, n, 14));
                break;
            case 189:
                cell->setFont(logFont(a.value(1).toByteArray(), font()));
                break;
            case 190:
                cell->setBackground(color(m));
                break;
            case 191:
                cell->setData(Qt::EditRole, a.value(1).toDouble());
                break;
            case 192:
                cell->setText(string(a, 1).left(32767));
                break;
            case 193:
                cell->setToolTip(string(a, 1).left(32767));
                break;
            case 194:
                cell->setForeground(color(m));
                break;
            case 195: {
                auto image = office::raster(office::picture(path(a, 1)));
                if (image.isNull())
                    return fail("无法读取单元格图片");
                cell->setIcon(QPixmap::fromImage(image));
                break;
            }
            case 196:
                if (m < 0 || m >= vertical.size())
                    return false;
                cell->setTextAlignment((cell->textAlignment() & Qt::AlignHorizontal_Mask) |
                                       int(vertical.at(m)));
                break;
            case 197:
                cell->setTextAlignment((cell->textAlignment() & Qt::AlignVertical_Mask) |
                                       int(horizontal.value(n, Qt::AlignLeft)));
                break;
            case 198: {
                auto items = cell->data(choicesRole).toString().split('|', Qt::SkipEmptyParts);
                items.append(string(a, 1).split('|', Qt::SkipEmptyParts));
                items.removeDuplicates();
                cell->setData(choicesRole, items.mid(0, 256).join('|'));
                break;
            }
            case 199:
            case 240:
                cell->setFlags(cell->flags().setFlag(Qt::ItemIsEditable, !(op == 199 ? n : m)));
                break;
            case 200:
                return cell->data(typeRole).toInt();
            case 201:
                if (m != 0 && m != 2 && m != 3)
                    return false;
                cell->setData(typeRole, m);
                cell->setFlags(cell->flags().setFlag(Qt::ItemIsUserCheckable, m != 0));
                if (m)
                    cell->setCheckState(Qt::Unchecked);
                else
                    cell->setData(Qt::CheckStateRole, {});
                break;
            default:
                return false;
        }
        dirty();
        return true;
    }
    if (!table)
        return false;
    int row = table->currentRow(), col = table->currentColumn(), rows = table->rowCount(),
        cols = table->columnCount();
    if (row < 0 || col < 0)
        return false;
    const auto ranges = table->selectedRanges();
    auto range = ranges.value(0);
    int count = 0;
    for (auto &span : ranges)
        count += span.columnCount() * span.rowCount();
    switch (op) {
        case 160:
            return rows > 1;
        case 161:
            return cols > 1;
        case 162:
        case 163:
            return mergeSplit(op - 13, true);
        case 164:
        case 165:
            return validSize(rows + 1, cols);
        case 166:
        case 167:
            return validSize(rows, cols + 1);
        case 168:
        case 169:
            return mergeSplit(op - 17, true);
        case 170:
            return table->columnSpan(row, col) > 1 || table->rowSpan(row, col) > 1;
        case 171:
            return ranges.size() == 1 && count > 1;
        case 172:
            return rows > 1;
        case 173:
            return cols > 1;
        case 184:
            return count;
        case 278:
            return count >= 2;
        case 145:
            if (rows <= 1)
                return false;
            table->removeRow(row);
            break;
        case 146:
            if (cols <= 1)
                return false;
            table->removeColumn(col);
            break;
        case 147:
        case 148:
            penMode = op == 147 ? 1 : 2;
            table->viewport()->setCursor(Qt::CrossCursor);
            return true;
        case 149:
        case 150:
        case 151:
        case 152:
            return mergeSplit(op, false);
        case 153:
            if (!validSize(rows + 1, cols))
                return false;
            table->insertRow(row + (n != 1));
            break;
        case 154:
            if (!validSize(rows, cols + 1))
                return false;
            table->insertColumn(col + (n != 1));
            break;
        case 155:
            for (int i = 0; i < rows; ++i)
                table->setRowHeight(i, table->rowHeight(row));
            break;
        case 156:
            for (int i = 0; i < cols; ++i)
                table->setColumnWidth(i, table->columnWidth(col));
            break;
        case 157: {
            bool ok = false;
            auto sort = QInputDialog::getItem(this, appName, "当前列排序", {"升序", "降序"}, 0, false, &ok);
            if (!ok)
                return false;
            QVector<QTableWidgetItem *> header;
            for (int c = 0; c < cols; ++c)
                header.append(table->takeItem(0, c));
            table->removeRow(0);
            table->sortItems(col, sort == "降序" ? Qt::DescendingOrder : Qt::AscendingOrder);
            table->insertRow(0);
            for (int c = 0; c < cols; ++c)
                if (header.at(c))
                    table->setItem(0, c, header.at(c));
            break;
        }
        case 158:
            if (!gridCommand(170, {}).toBool())
                return false;
            table->setSpan(row, col, 1, 1);
            break;
        case 159:
            if (!gridCommand(171, {}).toBool())
                return false;
            table->setSpan(range.topRow(), range.leftColumn(), range.rowCount(), range.columnCount());
            break;
        case 257:
        case 258: {
            if (count < 2 || ranges.size() != 1)
                return false;
            if (op == 258) {
                QStringList modes{"自动", "复制", "等差", "等比"};
                auto mode = QInputDialog::getItem(this, appName, "填充类型", modes, 0, false);
                if ((n = modes.indexOf(mode)) < 0)
                    return false;
            }
            int first = range.topRow(), left = range.leftColumn();
            auto initial = cellAt(table, first, left)->text();
            auto second =
                range.columnCount() > 1 ? cellAt(table, first, left + 1) : cellAt(table, first + 1, left);
            bool numeric = false, hasStep = false;
            auto base = initial.toDouble(&numeric), next = second->text().toDouble(&hasStep);
            double diff = hasStep ? next - base : 1., factor = hasStep && base ? next / base : 2.;
            if (n == 0)
                n = numeric && hasStep ? 2 : 1;
            if (n != 1 && !numeric)
                return false;
            int i = 0;
            for (int r = first; r <= range.bottomRow(); ++r)
                for (int c = left; c <= range.rightColumn(); ++c, ++i) {
                    auto target = cellAt(table, r, c);
                    if (n == 1)
                        target->setText(initial);
                    else {
                        auto v = n == 2 ? base + i * diff : base * std::pow(factor, i);
                        if (!std::isfinite(v))
                            return false;
                        target->setData(Qt::EditRole, v);
                    }
                }
            break;
        }
        default:
            return false;
    }
    dirty();
    return true;
}

bool Editor::formatSelection(const QTextCharFormat &format) {
    auto edit = area();
    auto cursor = edit->textCursor();
    if (cursor.hasSelection())
        cursor.mergeCharFormat(format);
    else
        edit->mergeCurrentCharFormat(format);
    dirty();
    return true;
}
QVariant Editor::editCommand(int op, const QVariantList &a) {
    auto edit = area();
    auto cursor = edit->textCursor();
    auto font = edit->currentFont();
    auto size = font.pointSize() > 0 ? font.pointSize() : qMax(1, qRound(font.pixelSize() * .75));
    auto block = cursor.blockFormat();
    auto name = string(a);
    int n = arg(a, 0);
    QTextCharFormat format;
    switch (op) {
        case 14:
        case 124:
        case 15: {
            auto search = op == 15 ? name
                                   : QInputDialog::getText(this, appName, "查找内容", QLineEdit::Normal,
                                                           cursor.selectedText());
            if (search.isEmpty())
                return false;
            if (op == 14) {
                if (!edit->find(search)) {
                    edit->moveCursor(QTextCursor::Start);
                    return edit->find(search);
                }
                return true;
            }
            bool accepted = true;
            auto replacement =
                op == 15 ? string(a, 1)
                         : QInputDialog::getText(this, appName, "替换为", QLineEdit::Normal, {}, &accepted);
            if (!accepted)
                return false;
            auto flags = arg(a, 2) ? QTextDocument::FindCaseSensitively : QTextDocument::FindFlags();
            QTextCursor at(edit->document());
            cursor.beginEditBlock();
            for (int i = 0; i < 65536; ++i) {
                at = edit->document()->find(search, at, flags);
                if (at.isNull() ||
                    edit->document()->characterCount() + qint64(replacement.size()) > textLimit)
                    break;
                at.insertText(replacement);
            }
            cursor.endEditBlock();
            return true;
        }
        case 16:
            edit->insertPlainText(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
            return true;
        case 17:
            paper()->footer = "{页码}";
            paper()->footAlign = 1;
            paper()->update();
            dirty();
            return true;
        case 18:
            edit->insertPlainText(QInputDialog::getText(this, appName, "插入符号"));
            return true;
        case 19:
            edit->copy();
            return true;
        case 20:
            edit->paste();
            return true;
        case 21:
            edit->cut();
            return true;
        case 22:
            edit->undo();
            return true;
        case 23:
            if (current() && !current()->text && !current()->lock) {
                auto item = current();
                choose({});
                paper()->items.removeOne(item);
                dirty();
            } else if (cursor.hasSelection())
                cursor.removeSelectedText();
            else
                edit->clear();
            return true;
        case 112:
            edit->redo();
            return true;
        case 120:
            if (auto table = grid())
                table->selectAll();
            else if (current() && !current()->text) {
                for (auto &item : paper()->items)
                    item->selected = true;
                paper()->update();
            } else
                edit->selectAll();
            return true;
        case 204:
            return fontData(font);
        case 205:
            format.setFont(logFont(a.value(0).toByteArray(), font));
            return formatSelection(format);
        case 206:
            defaultFont = logFont(a.value(0).toByteArray(), font);
            edit->document()->setDefaultFont(defaultFont);
            dirty();
            return true;
        case 207:
            return bgr(edit->textColor());
        case 208:
            format.setForeground(color(n));
            return formatSelection(format);
        case 209:
            return cursor.charFormat().background().style() != Qt::NoBrush;
        case 210:
            format.setBackground(n ? QBrush(QColor("#FFFF99")) : QBrush(Qt::NoBrush));
            return formatSelection(format);
        case 211:
            return size < 400;
        case 212:
            return size > 1;
        case 213:
        case 214:
            format.setFontPointSize(qBound(1, size + (op == 213 ? 1 : -1), 400));
            return formatSelection(format);
        case 216: {
            int where = arg(a, 1);
            auto text = string(a, 2);
            if (!name.isEmpty()) {
                if (auto item = find(name); item && item->text)
                    edit = item->text;
                else {
                    auto entry = locate(name);
                    if (!entry)
                        return fail("找不到指定文本框或单元格");
                    auto existing = entry.cell->text();
                    if (text.size() > 32767 - existing.size())
                        return fail("单元格文本过长");
                    entry.cell->setText(where == 0 ? text + existing : existing + text);
                    return true;
                }
            } else
                edit = paper()->body;
            if (text.size() > textLimit - edit->document()->characterCount())
                return fail("文本长度超限");
            if (where == 0)
                edit->moveCursor(QTextCursor::Start);
            if (where == 1)
                edit->moveCursor(QTextCursor::End);
            edit->insertPlainText(text);
            return true;
        }
        case 217:
            return qMax(0, horizontal.indexOf(block.alignment() & Qt::AlignHorizontal_Mask));
        case 218:
            block.setAlignment(horizontal.value(n, Qt::AlignLeft));
            break;
        case 219:
            return block.textIndent() > 0;
        case 220:
            block.setTextIndent(n ? 2 * QFontMetrics(font).height() : 0);
            break;
        case 221: {
            auto type = cursor.charFormat().verticalAlignment();
            return type == QTextCharFormat::AlignSuperScript ? 1
                   : type == QTextCharFormat::AlignSubScript ? 2
                                                             : 0;
        }
        case 222:
            format.setVerticalAlignment(n == 1   ? QTextCharFormat::AlignSuperScript
                                        : n == 2 ? QTextCharFormat::AlignSubScript
                                                 : QTextCharFormat::AlignNormal);
            formatSelection(format);
            return qBound(0, n, 2);
        case 223:
            block.setLineHeight(qBound(1, n, 1000), QTextBlockFormat::FixedHeight);
            block.setLeftMargin(qBound(0, arg(a, 3), 1000));
            block.setAlignment(horizontal.value(arg(a, 1), Qt::AlignLeft));
            break;
        case 224:
            if (name.isEmpty() || users.contains(name))
                return false;
            users.append(name);
            if (user.isEmpty())
                user = name;
            return true;
        case 225:
            if (!users.removeOne(name))
                return false;
            if (user == name)
                user = users.value(0);
            return true;
        case 226:
            return user;
        case 227:
            if (!users.contains(name))
                return false;
            user = name;
            return true;
        case 228:
        case 229:
            setUpdatesEnabled(op == 229);
            return true;
        case 231: {
            QString text = cursor.selectedText();
            if (text.isEmpty()) {
                auto line = cursor.block().text();
                int pos = cursor.positionInBlock();
                int first = line.lastIndexOf('{', qMin(pos, line.size() - 1)),
                    last = line.indexOf('}', pos);
                if (first < 0 || last < first)
                    return fail("请将光标置于花括号菜单文本中");
                int start = cursor.block().position();
                cursor.setPosition(start + first);
                cursor.setPosition(start + last + 1, QTextCursor::KeepAnchor);
                text = cursor.selectedText();
            }
            if (!text.startsWith('{') || !text.endsWith('}'))
                return false;
            auto entries = text.mid(1, text.size() - 2).split(',', Qt::SkipEmptyParts);
            bool ok = false;
            auto chosen = QInputDialog::getItem(this, appName, "文本菜单", entries, 0, false, &ok);
            if (ok)
                cursor.insertText(chosen);
            return ok;
        }
        case 233:
            return QFontDatabase().families();
        case 234: {
            bool ok = false;
            int indent = QInputDialog::getInt(this, appName, "首行缩进（像素）", qRound(block.textIndent()),
                                              0, 1000, 1, &ok);
            if (!ok)
                return false;
            block.setTextIndent(indent);
            break;
        }
        case 242:
            return zoom;
        case 243:
            zoom = qBound(10, n, 400);
            refresh();
            return true;
        case 277: {
            bool ok = false;
            auto chosen = QFontDialog::getFont(&ok, font, this, appName + "  " + sampleText);
            if (!ok)
                return false;
            format.setFont(chosen);
            return formatSelection(format);
        }
        case 281:
            sampleText = name.isEmpty() ? "办公组件 Ewd" : name;
            return true;
        case 282:
            appName = name.isEmpty() ? "办公组件" : name;
            return true;
        default:
            return false;
    }
    cursor.setBlockFormat(block);
    dirty();
    return true;
}

QVariant Editor::revisionCommand(int op, const QVariantList &a) {
    auto key = string(a);
    switch (op) {
        case 260:
            return tracking;
        case 261:
            tracking = arg(a, 0) != 0;
            return true;
        case 262:
            return addedColor.value(key, 255);
        case 263:
            addedColor[key] = arg(a, 1);
            return true;
        case 264:
            return deletedColor.value(key, 16711680);
        case 265:
            deletedColor[key] = arg(a, 1);
            return true;
        case 269:
            edits.clear();
            revision = -1;
            return true;
        case 272: {
            QDialog dialog(this);
            dialog.setWindowTitle("修订记录");
            auto list = new QListWidget(&dialog);
            for (const auto &edit : edits) {
                auto line = new QListWidgetItem(edit.author + " " + edit.after.left(100), list);
                line->setForeground(color(edit.after.size() > edit.before.size()
                                              ? addedColor.value(edit.author, 255)
                                              : deletedColor.value(edit.author, 16711680)));
            }
            auto layout = new QVBoxLayout(&dialog);
            layout->addWidget(list);
            connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);
            if (dialog.exec() == QDialog::Accepted)
                revision = list->currentRow();
            return true;
        }
        default:
            break;
    }
    if (edits.isEmpty())
        return false;
    if (op == 271) {
        while (!edits.isEmpty()) {
            revision = edits.size() - 1;
            if (!revisionCommand(270, {}).toBool())
                return false;
        }
        return true;
    }
    if (op == 266 || op == 267)
        revision = (revision + edits.size() + (op == 266 ? 1 : -1)) % edits.size();
    if (revision < 0 || revision >= edits.size())
        return false;
    auto edit = edits.at(revision);
    if (op != 268 && edit.editor) {
        int start = 0, tail = 0;
        int common = qMin(edit.before.size(), edit.after.size());
        while (start < common && edit.before.at(start) == edit.after.at(start))
            ++start;
        while (tail < common - start &&
               edit.before.at(edit.before.size() - tail - 1) == edit.after.at(edit.after.size() - tail - 1))
            ++tail;
        auto cursor = edit.editor->textCursor();
        auto text = edit.editor->toPlainText();
        int length = edit.after.size() - start - tail;
        if (start > text.size() || text.mid(start, length) != edit.after.mid(start, length))
            return fail("后续编辑已改变此处内容，请先处理较新的修订");
        cursor.setPosition(start);
        cursor.setPosition(start + length, QTextCursor::KeepAnchor);
        if (op == 270) {
            QScopedValueRollback<bool> guard(tracking, false);
            cursor.insertText(edit.before.mid(start, edit.before.size() - start - tail));
        } else {
            edit.editor->setTextCursor(cursor);
            edit.editor->setFocus();
            return true;
        }
    }
    edits.removeAt(revision);
    revision = qMin(revision, edits.size() - 1);
    return true;
}

bool Editor::sheetFile(const QString &file, bool reading) {
    auto app = std::make_shared<office::Node>(office::Kind::ExcelApp);
    auto book = office::excelNode(office::Kind::Workbook);
    app->invoke(0, {});
    if (!book->bind(app, !reading))
        return false;
    if (reading) {
        if (!book->invoke(14, {file}))
            return fail(book->errorMessage);
        if (book->pageCount() > pageLimit)
            return fail("工作表数量超限");
        int total = 0;
        for (int i = 0; i < book->pageCount(); ++i) {
            if (!book->go(i))
                return false;
            if (i && !insertSheet(i))
                return false;
            sheet().name = book->get("表格名").toString();
            auto extent = office::worksheetExtent(book);
            int rows = qMax(1, extent.height()), cols = qMax(1, extent.width());
            if (!validSize(rows, cols) || (total += rows * cols) > cellLimit)
                return fail("工作表区域超过组件可编辑范围");
            auto item = add(21, {200, 200, 1700, 2300}, {}, rows, cols);
            if (!item)
                return false;
            auto table = item->table;
            for (int r = 0; r < rows; ++r)
                for (int c = 0; c < cols; ++c) {
                    if (!book->set("首单元格", cellName(r, c)))
                        return false;
                    auto value = book->get("内容").toString();
                    if (!value.isEmpty())
                        cellAt(table, r, c)->setText(value);
                }
        }
        active = 0;
        refresh();
        return true;
    }
    int start = extension(file) == "xlsx" ? 0 : active;
    int end = extension(file) == "xlsx" ? sheets.size() : active + 1;
    for (int i = start; i < end; ++i) {
        if (i > start && !book->invoke(21, {}))
            return false;
        if (!book->set("表格名", sheets.at(i).name))
            return fail(book->errorMessage);
        int row = 0;
        auto put = [&](int r, int c, const QString &value) {
            return value.isEmpty() || (book->set("首单元格", cellName(r, c)) && book->set("内容", value));
        };
        for (const auto &page : sheets.at(i).pages) {
            auto body = page->paper->body;
            if (!body->document()->isEmpty())
                for (auto line : body->toPlainText().split('\n')) {
                    int col = 0;
                    for (auto field : line.split('\t'))
                        if (!put(row, col++, field))
                            return fail(book->errorMessage);
                    ++row;
                }
            for (auto &item : page->paper->items)
                if (auto table = item->table.data()) {
                    if (row > 0)
                        ++row;
                    for (int r = 0; r < table->rowCount(); ++r)
                        for (int c = 0; c < table->columnCount(); ++c) {
                            auto cell = table->item(r, c);
                            if (cell && !put(row + r, c, cell->text()))
                                return fail(book->errorMessage);
                        }
                    row += table->rowCount();
                }
        }
    }
    return book->invoke(16, {file}) || fail(book->errorMessage);
}
namespace word {
const QString main = "word/document.xml";
const QString w = "w:";
QString twips(int value) {
    return QString::number(qRound(value * 1440. / 254.));
}
int mm(QString value) {
    return qRound(qBound(0., value.toDouble() * 254. / 1440., 15000.));
}
void paragraph(Element parent, const QString &text, const QTextCharFormat &format = {}) {
    auto run = append(parent, "w:r");
    if (!format.isEmpty()) {
        auto pr = append(run, "w:rPr");
        auto font = format.font();
        if (!font.family().isEmpty())
            append(pr, "w:rFonts", {{"w:ascii", font.family()}, {"w:eastAsia", font.family()}});
        if (font.bold())
            append(pr, "w:b");
        if (font.italic())
            append(pr, "w:i");
        if (font.underline())
            append(pr, "w:u", {{"w:val", "single"}});
        if (font.pointSize() > 0)
            append(pr, "w:sz", {{"w:val", QString::number(qMin(font.pointSize(), 819) * 2)}});
        if (format.foreground().style() != Qt::NoBrush)
            append(pr, "w:color", {{"w:val", format.foreground().color().name().mid(1)}});
    }
    setText(append(run, "w:t", {{"xml:space", "preserve"}}), text);
}
void paragraphs(Element parent, TextArea *editor) {
    for (auto block = editor->document()->begin(); block.isValid(); block = block.next()) {
        auto p = append(parent, "w:p");
        auto align = block.blockFormat().alignment();
        auto mode = align & Qt::AlignHCenter   ? "center"
                    : align & Qt::AlignRight   ? "right"
                    : align & Qt::AlignJustify ? "both"
                                               : "left";
        append(append(p, "w:pPr"), "w:jc", {{"w:val", mode}});
        for (auto it = block.begin(); it != block.end(); ++it) {
            auto fragment = it.fragment();
            paragraph(p, fragment.text(), fragment.charFormat());
        }
    }
}
void addParagraph(TextArea *editor, Element p, bool newline) {
    QTextCursor cursor(editor->document());
    cursor.movePosition(QTextCursor::End);
    if (newline)
        cursor.insertBlock();
    auto mode = child(child(p, "pPr"), "jc").attribute("w:val");
    QTextBlockFormat block;
    block.setAlignment(mode == "center"  ? Qt::AlignHCenter
                       : mode == "right" ? Qt::AlignRight
                       : mode == "both"  ? Qt::AlignJustify
                                         : Qt::AlignLeft);
    cursor.setBlockFormat(block);
    for (auto run : children(p, "r")) {
        auto style = child(run, "rPr");
        QTextCharFormat fmt;
        auto family = child(style, "rFonts").attribute("w:ascii");
        if (!family.isEmpty())
            fmt.setFontFamily(family.left(255));
        auto value = child(style, "sz").attribute("w:val").toInt();
        if (value > 0)
            fmt.setFontPointSize(qMin(value, 1638) * .5);
        if (!child(style, "b").isNull() && child(style, "b").attribute("w:val") != "0")
            fmt.setFontWeight(QFont::Bold);
        if (!child(style, "i").isNull() && child(style, "i").attribute("w:val") != "0")
            fmt.setFontItalic(true);
        if (!child(style, "u").isNull() && child(style, "u").attribute("w:val") != "none")
            fmt.setFontUnderline(true);
        auto ink = QColor("#" + child(style, "color").attribute("w:val"));
        if (ink.isValid())
            fmt.setForeground(ink);
        for (auto node : children(run)) {
            auto kind = office::localName(node);
            if (kind == "t")
                cursor.insertText(node.text(), fmt);
            if (kind == "tab")
                cursor.insertText("\t", fmt);
            if (kind == "br" && node.attribute("w:type") != "page")
                cursor.insertBlock();
        }
    }
}
void decoration(office::Package &package, Element section, QString role, QString text, int align) {
    if (text.isEmpty())
        return;
    auto part = "word/" + role + "1.xml";
    auto header = office::xml(role == "header" ? "w:hdr" : "w:ftr", {{"xmlns:w", office::wordNs}});
    auto p = append(header.documentElement(), "w:p");
    append(append(p, "w:pPr"), "w:jc", {{"w:val", align == 1 ? "center" : align == 2 ? "right" : "left"}});
    if (text == "{页码}")
        paragraph(append(p, "w:fldSimple", {{"w:instr", "PAGE"}}), "1");
    else
        paragraph(p, text);
    package.put(part, header, office::officeMime + "wordprocessingml." + role + "+xml");
    append(section, w + role + "Reference",
           {{"w:type", "default"}, {"r:id", package.link(main, role, part)}});
}
} // namespace word

bool Editor::wordFile(const QString &file, bool reading) {
    office::Package package;
    using namespace word;
    if (reading) {
        if (!package.open(file, main))
            return fail("DOCX 文档格式无效或包含宏、外部关系");
        auto body = child(package.root(main), "body"), section = child(body, "sectPr");
        if (body.isNull())
            return false;
        auto size = child(section, "pgSz"), margin = child(section, "pgMar");
        auto header = joinedText(package.root(package.byType(main, "header")));
        auto footer = joinedText(package.root(package.byType(main, "footer")));
        auto setup = [&] {
            auto p = paper();
            p->header = header;
            p->footer = footer;
            int width = mm(size.attribute("w:w")), height = mm(size.attribute("w:h"));
            if (width >= 100 && height >= 100)
                p->dimensions = {width, height};
            if (!margin.isNull())
                p->margins = {mm(margin.attribute("w:left")), mm(margin.attribute("w:top")),
                              mm(margin.attribute("w:right")), mm(margin.attribute("w:bottom"))};
            p->arrange();
        };
        setup();
        int total = 0, paragraphs = 0;
        for (auto node : office::children(body)) {
            auto kind = office::localName(node);
            if (kind == "p") {
                bool newPage = false;
                for (auto br : office::descendants(node, "br"))
                    if (br.attribute("w:type") == "page")
                        newPage = true;
                if (newPage) {
                    if (!pageCommand(42, {}).toBool())
                        return false;
                    setup();
                    paragraphs = 0;
                }
                auto images = office::descendants(node, "imagedata");
                images += office::descendants(node, "blip");
                for (auto el : images) {
                    auto id = el.attribute("r:id", el.attribute("r:embed"));
                    auto image = package.image(main, id);
                    if (image.isNull())
                        continue;
                    auto item = add(11);
                    if (!item)
                        return false;
                    item->art->image = image;
                }
                if (!newPage || !joinedText(node).isEmpty())
                    word::addParagraph(paper()->body, node, paragraphs++ != 0);
                if (paragraphs > 50000 || paper()->body->document()->characterCount() > textLimit)
                    return fail("文档文本超限");
            } else if (kind == "tbl") {
                auto rows = office::children(node, "tr");
                int cols = 0;
                for (auto row : rows)
                    cols = qMax(cols, office::children(row, "tc").size());
                if (!validSize(rows.size(), cols) || (total += rows.size() * cols) > cellLimit)
                    return fail("表格大小超限");
                auto alias = child(child(node, "tblPr"), "tblCaption").attribute("w:val");
                if (find(alias))
                    alias.clear();
                auto item = add(21, {}, alias, rows.size(), cols);
                if (!item)
                    return false;
                int r = 0;
                for (auto row : rows) {
                    int c = 0;
                    for (auto tc : office::children(row, "tc")) {
                        auto cell = cellAt(item->table, r, c++);
                        cell->setText(joinedText(tc).left(32767));
                        auto mark = office::descendants(tc, "bookmarkStart").value(0);
                        cell->setData(aliasRole, mark.attribute("w:name"));
                        auto fill = QColor("#" + child(child(tc, "tcPr"), "shd").attribute("w:fill"));
                        if (fill.isValid())
                            cell->setBackground(fill);
                    }
                    ++r;
                }
            }
        }
        sheet().index = 0;
        refresh();
        return true;
    }
    auto doc = office::xml("w:document", {{"xmlns:w", office::wordNs},
                                          {"xmlns:r", office::relNs},
                                          {"xmlns:v", "urn:schemas-microsoft-com:vml"}});
    package.init(main, doc, office::officeMime + "wordprocessingml.document.main+xml");
    auto body = append(doc.documentElement(), "w:body");
    bool after = false;
    int number = 0;
    for (const auto &entry : qAsConst(sheets))
        for (const auto &page : entry.pages) {
            if (after)
                append(append(append(body, "w:p"), "w:r"), "w:br", {{"w:type", "page"}});
            after = true;
            auto canvas = page->paper;
            word::paragraphs(body, canvas->body);
            for (auto &item : canvas->items) {
                if (item->text)
                    word::paragraphs(body, item->text);
                else if (auto grid = item->table.data()) {
                    auto table = append(body, "w:tbl"), props = append(table, "w:tblPr");
                    auto borders = append(props, "w:tblBorders");
                    for (auto edge : {"top", "left", "bottom", "right", "insideH", "insideV"})
                        append(borders, w + edge,
                               {{"w:val", "single"}, {"w:sz", "4"}, {"w:color", "808080"}});
                    append(props, "w:tblCaption", {{"w:val", item->name}});
                    auto columns = append(table, "w:tblGrid");
                    for (int c = 0; c < grid->columnCount(); ++c)
                        append(columns, "w:gridCol", {{"w:w", twips(units(grid->columnWidth(c)))}});
                    for (int r = 0; r < grid->rowCount(); ++r) {
                        auto row = append(table, "w:tr");
                        for (int c = 0; c < grid->columnCount(); ++c) {
                            auto tc = append(row, "w:tc");
                            auto cell = grid->item(r, c);
                            if (cell && cell->background().style() != Qt::NoBrush)
                                append(append(tc, "w:tcPr"), "w:shd",
                                       {{"w:fill", cell->background().color().name().mid(1)}});
                            auto p = append(tc, "w:p");
                            if (!cell)
                                continue;
                            auto alias = cell->data(aliasRole).toString(), id = QString::number(++number);
                            if (!alias.isEmpty())
                                append(p, "w:bookmarkStart", {{"w:id", id}, {"w:name", alias}});
                            QTextCharFormat fmt;
                            if (cell->data(Qt::FontRole).isValid())
                                fmt.setFont(cell->font());
                            if (cell->foreground().style() != Qt::NoBrush)
                                fmt.setForeground(cell->foreground());
                            word::paragraph(p, cell->text(), fmt);
                            if (!alias.isEmpty())
                                append(p, "w:bookmarkEnd", {{"w:id", id}});
                        }
                    }
                } else if (item->widget) {
                    auto box = item->widget->size();
                    if (qint64(box.width()) * box.height() > 16000000)
                        return fail("文档图像过大");
                    QImage image(box, QImage::Format_ARGB32_Premultiplied);
                    image.fill(Qt::transparent);
                    item->widget->render(&image);
                    QBuffer bytes;
                    if (!bytes.open(QIODevice::WriteOnly) || !image.save(&bytes, "PNG"))
                        return false;
                    auto id = package.embedPng(main, bytes.data());
                    if (id.isEmpty())
                        return fail("文档图像数量或大小超限");
                    auto picture = append(append(append(body, "w:p"), "w:r"), "w:pict");
                    auto style =
                        QString("width:%1pt;height:%2pt").arg(box.width() * .75).arg(box.height() * .75);
                    append(append(picture, "v:rect", {{"style", style}, {"stroked", "f"}}), "v:imagedata",
                           {{"r:id", id}});
                }
            }
        }
    auto first = sheets.first().pages.first()->paper;
    auto section = append(body, "w:sectPr");
    decoration(package, section, "header", first->header, first->headAlign);
    decoration(package, section, "footer", first->footer, first->footAlign);
    auto m = first->margins;
    append(section, "w:pgSz",
           {{"w:w", twips(first->dimensions.width())}, {"w:h", twips(first->dimensions.height())}});
    append(section, "w:pgMar",
           {{"w:top", twips(m.top())},
            {"w:left", twips(m.left())},
            {"w:bottom", twips(m.bottom())},
            {"w:right", twips(m.right())},
            {"w:header", "720"},
            {"w:footer", "720"},
            {"w:gutter", "0"}});
    return package.save(file) || fail("无法保存 DOCX 文档");
}

bool Editor::load(const QString &file) {
    if (lockedFile || !localDocumentPath(file))
        return fail("请提供可读取的本地文档路径");
    QScopedValueRollback<bool> block(lockedFile, true);
    notify("即将打开文件");
    auto old = sheets;
    auto oldEdits = edits;
    auto oldMenus = menus;
    auto oldAliases = aliases;
    auto previous = currentFile;
    int index = active, oldRevision = revision;
    bool changed = modified;
    bool ok = false;
    {
        QScopedValueRollback<bool> quiet(silent, true);
        reset();
        auto type = extension(file);
        if (type == "docx")
            ok = wordFile(file, true);
        else if (type == "xlsx" || type == "csv" || type == "tsv")
            ok = sheetFile(file, true);
        else if (type == "txt") {
            QString value;
            ok = office::readText(file, value) && value.size() <= textLimit;
            if (ok)
                paper()->body->setPlainText(value);
        } else
            fail("支持本地 DOCX、XLSX、CSV、TSV、TXT，不支持原版 EWD、OST");
        if (ok) {
            currentFile = file;
            modified = false;
        } else {
            if (diagnostic.isEmpty())
                fail("无法读取本地文档内容");
            sheets = std::move(old);
            active = index;
            edits = std::move(oldEdits);
            revision = oldRevision;
            menus = std::move(oldMenus);
            aliases = std::move(oldAliases);
            currentFile = previous;
            modified = changed;
            refresh();
        }
    }
    if (ok)
        notify("打开文件完毕");
    return ok;
}
bool Editor::save(const QString &file, bool updateFile) {
    if (lockedFile || !localDocumentPath(file))
        return fail("请指定本地文档路径");
    QScopedValueRollback<bool> block(lockedFile, true);
    if (updateFile)
        notify("即将保存文件");
    bool ok = false;
    auto type = extension(file);
    if (type == "docx")
        ok = wordFile(file, false);
    else if (type == "xlsx" || type == "csv" || type == "tsv")
        ok = sheetFile(file, false);
    else if (type == "txt")
        ok = office::saveLocal(file, sheetText().toUtf8());
    else
        return fail("不写入 EWD、OST 等私有格式，请指定 DOCX、XLSX、CSV、TSV 或 TXT");
    if (!ok) {
        if (diagnostic.isEmpty())
            fail("本地文档保存失败");
        return false;
    }
    if (updateFile) {
        currentFile = file;
        modified = false;
        notify("保存文件完毕");
    }
    return true;
}
bool Editor::print(int op, bool ask) {
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QSizeF(paper()->dimensions) / 10., QPageSize::Millimeter));
    auto render = [this](QPrinter *device) {
        QPainter p(device);
        if (!p.isActive())
            return;
        int i = 0;
        for (auto &page : sheet().pages) {
            if (i++ && !device->newPage())
                break;
            auto canvas = page->paper;
            QScopedValueRollback<bool> quiet(canvas->printing, true);
            auto scale = qMin(double(device->width()) / canvas->width(),
                              double(device->height()) / canvas->height());
            p.save();
            p.scale(scale, scale);
            canvas->render(&p);
            p.restore();
        }
    };
    if (op == 274) {
        QPrintPreviewDialog preview(&printer, this);
        connect(&preview, &QPrintPreviewDialog::paintRequested, &preview, render);
        preview.exec();
        return true;
    }
    if (ask || op == 275 || options.value("打印参数设置对话框")) {
        QPrintDialog dialog(&printer, this);
        if (dialog.exec() != QDialog::Accepted)
            return false;
    }
    if (op == 273)
        render(&printer);
    return true;
}
QVariant Editor::fileCommand(int op, const QVariantList &a) {
    auto name = path(a);
    switch (op) {
        case 0:
        case 230:
            if (!string(a, 1).isEmpty())
                return fail("不支持加密文档");
            if (name.isEmpty() && (op == 230 || a.value(2).isNull() || arg(a, 2)))
                name = QFileDialog::getOpenFileName(this, appName, {},
                                                    "办公文档 (*.docx *.xlsx *.csv *.tsv *.txt)");
            return !name.isEmpty() && load(name);
        case 1:
        case 3:
            if (name.isEmpty())
                name = op == 1 ? currentFile
                               : QFileDialog::getSaveFileName(
                                     this, appName, {},
                                     "Word 文档 (*.docx);;Excel 工作簿 (*.xlsx);;文本文件 (*.txt)");
            return !name.isEmpty() && save(name);
        case 2:
            reset();
            return true;
        case 4:
            return office::saveLocal(name, sheetText().toUtf8());
        case 6:
        case 7:
        case 8: {
            if (!temporary)
                temporary = std::make_unique<QTemporaryDir>();
            if (!temporary->isValid()) {
                fail("无法创建临时目录");
                return {};
            }
            if (op == 6) {
                if (name.isEmpty() || name != QFileInfo(name).fileName() || name.contains(':'))
                    return {};
                auto file = temporary->filePath(name);
                return save(file, false) ? file : QString();
            }
            if (op == 7) {
                auto file = temporary->filePath("内容.docx");
                QByteArray bytes;
                if (!save(file, false) || !office::readLocal(file, bytes))
                    return QByteArray();
                return bytes;
            }
            auto data = a.value(0).toByteArray();
            if (data.isEmpty())
                return {};
            auto file = temporary->filePath(QUuid::createUuid().toString(QUuid::WithoutBraces) + ".docx");
            if (!office::saveLocal(file, data) || !load(file)) {
                QFile::remove(file);
                return QString();
            }
            return file;
        }
        case 11:
            modified = arg(a, 0) != 0;
            return true;
        case 12:
            return modified;
        case 13:
            return currentFile;
        case 273:
        case 274:
        case 275:
            return print(op, arg(a, 0));
        case 276:
            return pageCommand(32, {a.value(0).isNull() ? false : !bool(arg(a, 0))});
        default:
            return false;
    }
}
QVariant Editor::invoke(int op, const QVariantList &a) {
    if (op == 285)
        return diagnostic;
    diagnostic.clear();
    if (op == 26 || op == 53 || op == 70 || op == 138 || op == 259) {
        auto handle = new Handle;
        handle->editor = this;
        return QVariant::fromValue<void *>(static_cast<Object *>(handle));
    }
    if (op <= 13 || op == 230 || (op >= 273 && op <= 276))
        return fileCommand(op, a);
    if ((op >= 27 && op <= 51) || op == 121)
        return pageCommand(op, a);
    if ((op >= 54 && op <= 69) || op == 215)
        return sheetCommand(op, a);
    if (op == 24 || (op >= 71 && op <= 111) || (op >= 113 && op <= 119) || op == 122 || op == 123 ||
        (op >= 125 && op <= 137) || (op >= 236 && op <= 238) || (op >= 250 && op <= 256) || op == 280 ||
        op == 286)
        return itemCommand(op, a);
    if ((op >= 139 && op <= 203) || (op >= 239 && op <= 241) || op == 257 || op == 258 || op == 278 ||
        op == 279 || op == 283 || op == 284)
        return gridCommand(op, a);
    if (op >= 260 && op <= 272)
        return revisionCommand(op, a);
    return editCommand(op, a);
}
} // namespace

QWidget *makeOA(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    return kind == "办公组件" ? new Editor(settings, parent) : nullptr;
}
bool bindOA(QObject *object, const QString &event, EventHandler handler) {
    auto editor = dynamic_cast<Editor *>(object);
    static const QStringList names{
        "组件鼠标左键被按下", "组件被双击",     "组件鼠标左键被放开", "字体被改变",
        "字号被改变",         "即将打开文件",   "打开文件完毕",       "即将保存文件",
        "保存文件完毕",       "单元格结束编辑", "单元格开始编辑",     "按钮对象被单击",
        "单元格被单击",       "组件按下某键",   "右键菜单被弹出",     "自定义右键菜单项被单击"};
    if (!editor || !names.contains(event, Qt::CaseInsensitive))
        return false;
    editor->bind(event, std::move(handler));
    return true;
}
std::optional<QString> readOA(QObject *object, const QString &key) {
    auto editor = dynamic_cast<Editor *>(object);
    if (!editor || !editor->options.contains(key))
        return std::nullopt;
    return editor->options.value(key) ? QString("真") : QString("假");
}
bool writeOA(QObject *object, const QString &key, const QString &value) {
    auto editor = dynamic_cast<Editor *>(object);
    if (!editor || !editor->options.contains(key))
        return false;
    editor->options[key] = truth(value);
    editor->configure();
    return true;
}
std::optional<QVariant> oaCommand(QObject *object, int op, const QVariantList &args) {
    if (auto editor = dynamic_cast<Editor *>(object))
        return editor->invoke(op, args);
    return std::nullopt;
}

extern "C" {
Object *e_oa_new() {
    return new Handle;
}
void e_oa_24(Handle *h, i32 a0) {
    h->call(24, {a0});
}
i32 e_oa_25(Handle *h) {
    return h->editor.isNull();
}
void e_oa_27(Handle *h, i32 *a0, i32 *a1) {
    auto r = h->call(27, {QVariant(), QVariant()}).toList();
    if (a0)
        *a0 = r.value(0).toInt();
    if (a1)
        *a1 = r.value(1).toInt();
}
void e_oa_28(Handle *h, i32 a0, i32 has0, i32 a1, i32 has1) {
    h->call(28, {has0 ? QVariant(a0) : QVariant(), has1 ? QVariant(a1) : QVariant()});
}
void e_oa_29(Handle *h, i32 *left, i32 *top, i32 *right, i32 *bottom) {
    const auto margins = h->call(29).toList();
    *left = margins.value(0).toInt();
    *top = margins.value(1).toInt();
    *right = margins.value(2).toInt();
    *bottom = margins.value(3).toInt();
}
void e_oa_30(Handle *h, i32 left, i32 top, i32 right, i32 bottom) {
    h->call(30, {QVariant::fromValue(QVariantList{left, top, right, bottom})});
}
i32 e_oa_31(Handle *h) {
    return h->call(31).toInt();
}
void e_oa_32(Handle *h, i32 a0) {
    h->call(32, {a0});
}
void e_oa_33(Handle *h, i32 a0) {
    h->call(33, {a0});
}
void e_oa_34(Handle *h) {
    h->call(34);
}
void e_oa_35(Handle *h) {
    h->call(35);
}
Object *e_oa_36(Handle *h) {
    return text(h->call(36).toString());
}
void e_oa_37(Handle *h, Object *a0, i32 a1) {
    h->call(37, {str(a0), a1});
}
Object *e_oa_38(Handle *h) {
    return text(h->call(38).toString());
}
void e_oa_39(Handle *h, Object *a0, i32 a1) {
    h->call(39, {str(a0), a1});
}
void e_oa_40(Handle *h) {
    h->call(40);
}
void e_oa_41(Handle *h) {
    h->call(41);
}
void e_oa_42(Handle *h) {
    h->call(42);
}
void e_oa_43(Handle *h) {
    h->call(43);
}
i32 e_oa_44(Handle *h) {
    return h->call(44).toInt();
}
i32 e_oa_45(Handle *h) {
    return h->call(45).toInt();
}
void e_oa_46(Handle *h, i32 a0) {
    h->call(46, {a0});
}
void e_oa_47(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3) {
    h->call(47, {a0, a1, a2, a3});
}
void e_oa_48(Handle *h, i32 a0) {
    h->call(48, {a0});
}
i32 e_oa_49(Handle *h, Object *a0, qint16 a1) {
    return h->call(49, {str(a0), a1}).toInt();
}
i32 e_oa_50(Handle *h, Object *a0, i32 a1, i32 a2, i32 a3) {
    return h->call(50, {str(a0), a1, a2, a3}).toInt();
}
void e_oa_51(Handle *h) {
    h->call(51);
}
i32 e_oa_54(Handle *h, qint16 a0, Object *a1) {
    return h->call(54, {a0, str(a1)}).toInt();
}
void e_oa_55(Handle *h, i32 a0) {
    h->call(55, {a0});
}
i32 e_oa_56(Handle *h, Object *a0) {
    return h->call(56, {str(a0)}).toInt();
}
i32 e_oa_57(Handle *h, Object *a0, Object *a1) {
    return h->call(57, {str(a0), str(a1)}).toInt();
}
Object *e_oa_58(Handle *h) {
    return text(h->call(58).toString());
}
i32 e_oa_59(Handle *h, Object *a0) {
    return h->call(59, {str(a0)}).toInt();
}
void e_oa_60(Handle *h) {
    h->call(60);
}
Object *e_oa_61(Handle *h) {
    return text(h->call(61).toString());
}
void e_oa_62(Handle *h) {
    h->call(62);
}
void e_oa_63(Handle *h) {
    h->call(63);
}
void e_oa_64(Handle *h) {
    h->call(64);
}
void e_oa_65(Handle *h, i32 a0) {
    h->call(65, {a0});
}
i32 e_oa_67(Handle *h) {
    return h->call(67).toInt();
}
i32 e_oa_68(Handle *h, Object *a0) {
    return h->call(68, {str(a0)}).toInt();
}
Object *e_oa_69(Handle *h, i32 a0) {
    return text(h->call(69, {a0}).toString());
}
i32 e_oa_71(Handle *h, Object *a0, Object *a1) {
    return h->call(71, {str(a0), str(a1)}).toInt();
}
i32 e_oa_72(Handle *h) {
    return h->call(72).toInt();
}
Object *e_oa_73(Handle *h) {
    return text(h->call(73).toString());
}
void e_oa_74(Handle *h, Object *a0, i32 *a1, i32 *a2) {
    auto r = h->call(74, {str(a0), QVariant(), QVariant()}).toList();
    if (a1)
        *a1 = r.value(0).toInt();
    if (a2)
        *a2 = r.value(1).toInt();
}
i32 e_oa_75(Handle *h, Object *a0, i32 a1, i32 has1, i32 a2, i32 has2) {
    return h->call(75, {str(a0), has1 ? QVariant(a1) : QVariant(), has2 ? QVariant(a2) : QVariant()})
        .toInt();
}
void e_oa_76(Handle *h, Object *a0, i32 *a1, i32 *a2) {
    auto r = h->call(76, {str(a0), QVariant(), QVariant()}).toList();
    if (a1)
        *a1 = r.value(0).toInt();
    if (a2)
        *a2 = r.value(1).toInt();
}
i32 e_oa_77(Handle *h, Object *a0, i32 a1, i32 has1, i32 a2, i32 has2) {
    return h->call(77, {str(a0), has1 ? QVariant(a1) : QVariant(), has2 ? QVariant(a2) : QVariant()})
        .toInt();
}
void e_oa_78(Handle *h, i32 a0) {
    h->call(78, {a0});
}
i32 e_oa_79(Handle *h) {
    return h->call(79).toInt();
}
i32 e_oa_80(Handle *h) {
    return h->call(80).toInt();
}
i32 e_oa_81(Handle *h) {
    return h->call(81).toInt();
}
i32 e_oa_82(Handle *h) {
    return h->call(82).toInt();
}
i32 e_oa_83(Handle *h) {
    return h->call(83).toInt();
}
i32 e_oa_84(Handle *h) {
    return h->call(84).toInt();
}
i32 e_oa_85(Handle *h) {
    return h->call(85).toInt();
}
i32 e_oa_86(Handle *h) {
    return h->call(86).toInt();
}
i32 e_oa_87(Handle *h) {
    return h->call(87).toInt();
}
i32 e_oa_88(Handle *h) {
    return h->call(88).toInt();
}
i32 e_oa_89(Handle *h) {
    return h->call(89).toInt();
}
i32 e_oa_90(Handle *h) {
    return h->call(90).toInt();
}
i32 e_oa_91(Handle *h) {
    return h->call(91).toInt();
}
i32 e_oa_92(Handle *h) {
    return h->call(92).toInt();
}
i32 e_oa_93(Handle *h) {
    return h->call(93).toInt();
}
i32 e_oa_94(Handle *h) {
    return h->call(94).toInt();
}
i32 e_oa_95(Handle *h) {
    return h->call(95).toInt();
}
void e_oa_96(Handle *h) {
    h->call(96);
}
void e_oa_97(Handle *h) {
    h->call(97);
}
void e_oa_98(Handle *h) {
    h->call(98);
}
void e_oa_99(Handle *h) {
    h->call(99);
}
void e_oa_100(Handle *h) {
    h->call(100);
}
void e_oa_101(Handle *h) {
    h->call(101);
}
void e_oa_102(Handle *h) {
    h->call(102);
}
void e_oa_103(Handle *h) {
    h->call(103);
}
void e_oa_104(Handle *h) {
    h->call(104);
}
void e_oa_105(Handle *h) {
    h->call(105);
}
void e_oa_106(Handle *h) {
    h->call(106);
}
void e_oa_107(Handle *h) {
    h->call(107);
}
void e_oa_108(Handle *h) {
    h->call(108);
}
void e_oa_109(Handle *h) {
    h->call(109);
}
void e_oa_110(Handle *h) {
    h->call(110);
}
void e_oa_111(Handle *h) {
    h->call(111);
}
i32 e_oa_113(Handle *h) {
    return h->call(113).toInt();
}
i32 e_oa_114(Handle *h) {
    return h->call(114).toInt();
}
i32 e_oa_115(Handle *h) {
    return h->call(115).toInt();
}
void e_oa_116(Handle *h) {
    h->call(116);
}
void e_oa_117(Handle *h) {
    h->call(117);
}
void e_oa_118(Handle *h, Object *a0, i32 a1) {
    h->call(118, {str(a0), a1});
}
void e_oa_119(Handle *h, i32 a0) {
    h->call(119, {a0});
}
void e_oa_121(Handle *h) {
    h->call(121);
}
void e_oa_122(Handle *h, Object *a0) {
    h->call(122, {str(a0)});
}
void e_oa_123(Handle *h) {
    h->call(123);
}
void e_oa_125(Handle *h) {
    h->call(125);
}
void e_oa_126(Handle *h) {
    h->call(126);
}
i32 e_oa_127(Handle *h) {
    return h->call(127).toInt();
}
void e_oa_128(Handle *h, i32 a0) {
    h->call(128, {a0});
}
Object *e_oa_129(Handle *h) {
    return decodeFont(h->call(129).toByteArray());
}
void e_oa_130(Handle *h, Object *a0) {
    h->call(130, {encodeFont(a0)});
}
i32 e_oa_131(Handle *h) {
    return h->call(131).toInt();
}
i32 e_oa_132(Handle *h, i32 a0) {
    return h->call(132, {a0}).toInt();
}
Object *e_oa_133(Handle *h) {
    return text(h->call(133).toString());
}
void e_oa_134(Handle *h, Object *a0) {
    h->call(134, {str(a0)});
}
i32 e_oa_135(Handle *h, Object *a0) {
    return h->call(135, {str(a0)}).toInt();
}
Object *e_oa_136(Handle *h, Object *a0) {
    return text(h->call(136, {str(a0)}).toString());
}
i32 e_oa_137(Handle *h, Object *a0, Object *a1) {
    return h->call(137, {str(a0), str(a1)}).toInt();
}
i32 e_oa_139(Handle *h) {
    return h->call(139).toInt();
}
i32 e_oa_140(Handle *h, Object *a0) {
    return h->call(140, {str(a0)}).toInt();
}
i32 e_oa_141(Handle *h, Object *a0) {
    return h->call(141, {str(a0)}).toInt();
}
i32 e_oa_142(Handle *h, Object *a0) {
    return h->call(142, {str(a0)}).toInt();
}
void e_oa_143(Handle *h, Object *a0, i32 a1) {
    h->call(143, {str(a0), a1});
}
Object *e_oa_144(Handle *h, Object *a0) {
    return text(h->call(144, {str(a0)}).toString());
}
i32 e_oa_145(Handle *h) {
    return h->call(145).toInt();
}
i32 e_oa_146(Handle *h) {
    return h->call(146).toInt();
}
void e_oa_147(Handle *h) {
    h->call(147);
}
void e_oa_148(Handle *h) {
    h->call(148);
}
void e_oa_149(Handle *h) {
    h->call(149);
}
void e_oa_150(Handle *h) {
    h->call(150);
}
void e_oa_151(Handle *h) {
    h->call(151);
}
void e_oa_152(Handle *h) {
    h->call(152);
}
void e_oa_153(Handle *h, i32 a0) {
    h->call(153, {a0});
}
void e_oa_154(Handle *h, i32 a0) {
    h->call(154, {a0});
}
void e_oa_155(Handle *h) {
    h->call(155);
}
void e_oa_156(Handle *h) {
    h->call(156);
}
void e_oa_157(Handle *h) {
    h->call(157);
}
void e_oa_158(Handle *h) {
    h->call(158);
}
void e_oa_159(Handle *h) {
    h->call(159);
}
i32 e_oa_160(Handle *h) {
    return h->call(160).toInt();
}
i32 e_oa_161(Handle *h) {
    return h->call(161).toInt();
}
i32 e_oa_162(Handle *h) {
    return h->call(162).toInt();
}
i32 e_oa_163(Handle *h) {
    return h->call(163).toInt();
}
i32 e_oa_164(Handle *h) {
    return h->call(164).toInt();
}
i32 e_oa_165(Handle *h) {
    return h->call(165).toInt();
}
i32 e_oa_166(Handle *h) {
    return h->call(166).toInt();
}
i32 e_oa_167(Handle *h) {
    return h->call(167).toInt();
}
i32 e_oa_168(Handle *h) {
    return h->call(168).toInt();
}
i32 e_oa_169(Handle *h) {
    return h->call(169).toInt();
}
i32 e_oa_170(Handle *h) {
    return h->call(170).toInt();
}
i32 e_oa_171(Handle *h) {
    return h->call(171).toInt();
}
i32 e_oa_172(Handle *h) {
    return h->call(172).toInt();
}
i32 e_oa_173(Handle *h) {
    return h->call(173).toInt();
}
void e_oa_174(Handle *h) {
    h->call(174);
}
void e_oa_175(Handle *h, Object *a0) {
    h->call(175, {str(a0)});
}
void e_oa_176(Handle *h) {
    h->call(176);
}
i32 e_oa_177(Handle *h, Object *a0) {
    return h->call(177, {str(a0)}).toInt();
}
i32 e_oa_178(Handle *h, Object *a0) {
    return h->call(178, {str(a0)}).toInt();
}
i32 e_oa_179(Handle *h, Object *a0) {
    return h->call(179, {str(a0)}).toInt();
}
double e_oa_180(Handle *h, Object *a0) {
    return h->call(180, {str(a0)}).toDouble();
}
Object *e_oa_181(Handle *h, Object *a0) {
    return text(h->call(181, {str(a0)}).toString());
}
Object *e_oa_182(Handle *h, Object *a0) {
    return text(h->call(182, {str(a0)}).toString());
}
i32 e_oa_183(Handle *h, Object *a0) {
    return h->call(183, {str(a0)}).toInt();
}
i32 e_oa_184(Handle *h) {
    return h->call(184).toInt();
}
Object *e_oa_185(Handle *h, Object *a0) {
    return text(h->call(185, {str(a0)}).toString());
}
Object *e_oa_186(Handle *h, Object *a0, i32 a1, i32 a2) {
    return text(h->call(186, {str(a0), a1, a2}).toString());
}
void e_oa_187(Handle *h) {
    h->call(187);
}
void e_oa_188(Handle *h, i32 a0) {
    h->call(188, {a0});
}
void e_oa_189(Handle *h, Object *a0, Object *a1) {
    h->call(189, {str(a0), encodeFont(a1)});
}
i32 e_oa_190(Handle *h, Object *a0, i32 a1) {
    return h->call(190, {str(a0), a1}).toInt();
}
void e_oa_191(Handle *h, Object *a0, double a1) {
    h->call(191, {str(a0), a1});
}
void e_oa_192(Handle *h, Object *a0, Object *a1) {
    h->call(192, {str(a0), str(a1)});
}
i32 e_oa_193(Handle *h, Object *a0, Object *a1) {
    return h->call(193, {str(a0), str(a1)}).toInt();
}
i32 e_oa_194(Handle *h, Object *a0, i32 a1) {
    return h->call(194, {str(a0), a1}).toInt();
}
void e_oa_195(Handle *h, Object *a0, Object *a1) {
    h->call(195, {str(a0), str(a1)});
}
i32 e_oa_196(Handle *h, Object *a0, i32 a1) {
    return h->call(196, {str(a0), a1}).toInt();
}
void e_oa_197(Handle *h, i32 a0) {
    h->call(197, {a0});
}
i32 e_oa_198(Handle *h, Object *a0, Object *a1) {
    return h->call(198, {str(a0), str(a1)}).toInt();
}
void e_oa_199(Handle *h, i32 a0) {
    h->call(199, {a0});
}
i32 e_oa_200(Handle *h, Object *a0) {
    return h->call(200, {str(a0)}).toInt();
}
void e_oa_201(Handle *h, Object *a0, i32 a1) {
    h->call(201, {str(a0), a1});
}
void e_oa_202(Handle *h, Object *a0, i32 a1, i32 a2) {
    h->call(202, {str(a0), a1, a2});
}
void e_oa_203(Handle *h, Object *a0, i32 a1, i32 a2) {
    h->call(203, {str(a0), a1, a2});
}
i32 e_oa_215(Handle *h) {
    return h->call(215).toInt();
}
i32 e_oa_236(Handle *h, Object *a0, Object *a1) {
    return h->call(236, {str(a0), str(a1)}).toInt();
}
i32 e_oa_237(Handle *h, Object *a0, i32 a1) {
    return h->call(237, {str(a0), a1}).toInt();
}
i32 e_oa_238(Handle *h, Object *a0) {
    return h->call(238, {str(a0)}).toInt();
}
Object *e_oa_239(Handle *h, Object *a0, i32 a1, i32 a2) {
    return text(h->call(239, {str(a0), a1, a2}).toString());
}
i32 e_oa_240(Handle *h, Object *a0, i32 a1) {
    return h->call(240, {str(a0), a1}).toInt();
}
void e_oa_241(Handle *h, Object *a0, i32 a1, i32 a2) {
    h->call(241, {str(a0), a1, a2});
}
void e_oa_250(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3, i32 a4, i32 a5) {
    h->call(250, {a0, a1, a2, a3, a4, a5});
}
void e_oa_251(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3) {
    h->call(251, {a0, a1, a2, a3});
}
void e_oa_252(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3, i32 a4, i32 a5) {
    h->call(252, {a0, a1, a2, a3, a4, a5});
}
void e_oa_253(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3) {
    h->call(253, {a0, a1, a2, a3});
}
void e_oa_254(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3, Object *a4) {
    h->call(254, {a0, a1, a2, a3, str(a4)});
}
i32 e_oa_255(Handle *h, double a0, double a1, Object *a2, Object *a3, i32 a4, Object *a5, i32 a6,
             Object *a7) {
    return h->call(255, {a0, a1, str(a2), str(a3), a4, str(a5), a6, str(a7)}).toInt();
}
void e_oa_256(Handle *h, Object *a0, i32 a1) {
    h->call(256, {str(a0), a1});
}
void e_oa_257(Handle *h, i32 a0) {
    h->call(257, {a0});
}
void e_oa_258(Handle *h) {
    h->call(258);
}
i32 e_oa_260(Handle *h) {
    return h->call(260).toInt();
}
void e_oa_261(Handle *h, i32 a0) {
    h->call(261, {a0});
}
i32 e_oa_262(Handle *h, Object *a0) {
    return h->call(262, {str(a0)}).toInt();
}
void e_oa_263(Handle *h, Object *a0, i32 a1) {
    h->call(263, {str(a0), a1});
}
i32 e_oa_264(Handle *h, Object *a0) {
    return h->call(264, {str(a0)}).toInt();
}
void e_oa_265(Handle *h, Object *a0, i32 a1) {
    h->call(265, {str(a0), a1});
}
void e_oa_266(Handle *h) {
    h->call(266);
}
void e_oa_267(Handle *h) {
    h->call(267);
}
void e_oa_268(Handle *h) {
    h->call(268);
}
void e_oa_269(Handle *h) {
    h->call(269);
}
void e_oa_270(Handle *h) {
    h->call(270);
}
void e_oa_271(Handle *h) {
    h->call(271);
}
void e_oa_272(Handle *h) {
    h->call(272);
}
i32 e_oa_278(Handle *h) {
    return h->call(278).toInt();
}
i32 e_oa_279(Handle *h) {
    return h->call(279).toInt();
}
void e_oa_280(Handle *h, i32 a0, i32 a1, i32 a2, i32 a3) {
    h->call(280, {a0, a1, a2, a3});
}
i32 e_oa_283(Handle *h, Object *a0, i32 a1, i32 a2, Object *a3) {
    return h->call(283, {str(a0), a1, a2, str(a3)}).toInt();
}
void e_oa_284(Handle *h, Object *a0, i32 a1, i32 a2, Object *a3) {
    h->call(284, {str(a0), a1, a2, str(a3)});
}
i32 e_oa_286(Handle *h, i32 rows, i32 cols, Object *name) {
    return h->call(286, {rows, cols, str(name)}).toInt();
}
}
} // namespace e::rt
