#include "datecontrols.hpp"
#include "dates.hpp"

namespace e::rt {
namespace {
class LunarGrid final : public QCalendarWidget {
public:
    int view = 0;
    QString pattern;
    explicit LunarGrid(QWidget *parent) : QCalendarWidget(parent) {
        setDateRange(QDate(1901, 2, 19), QDate(2048, 12, 31));
        setFirstDayOfWeek(Qt::Sunday);
        setVerticalHeaderFormat(NoVerticalHeader);
        setHorizontalHeaderFormat(SingleLetterDayNames);
        setLocale(QLocale(QLocale::Chinese, QLocale::China));
    }
    void paintCell(QPainter *p, const QRect &rect, const QDate &date) const override {
        auto lunar = calendarInfo(date);
        if (!lunar.year)
            return QCalendarWidget::paintCell(p, rect, date);
        p->save();
        bool selected = date == selectedDate();
        bool current = date.month() == monthShown();
        if (selected)
            p->fillRect(rect, palette().highlight());
        if (date == QDate::currentDate()) {
            p->setPen(Qt::red);
            p->drawRect(rect.adjusted(0, 0, -1, -1));
        }
        auto upper = QString::number(date.day());
        auto lower =
            lunar.term.isEmpty() ? (lunar.day == 1 ? lunar.lunarMonth : lunar.lunarDay) : lunar.term;
        if (view)
            upper.swap(lower);
        auto font = p->font();
        int half = rect.height() / 2;
        auto fg = selected  ? palette().highlightedText().color()
                  : current ? palette().text().color()
                            : QColor(Qt::gray);
        p->setPen(fg);
        if (half < 10)
            p->drawText(rect, Qt::AlignCenter, upper);
        else {
            font.setPixelSize(qBound(9, half - 1, 17));
            p->setFont(font);
            p->drawText(rect.adjusted(0, 0, 0, -half), Qt::AlignCenter, upper);
            font.setPixelSize(qBound(8, half - 2, 12));
            p->setFont(font);
            if (!selected && current)
                p->setPen(lunar.term.isEmpty() ? QColor(84, 88, 100) : QColor(177, 43, 24));
            p->drawText(rect.adjusted(0, half, 0, 0), Qt::AlignCenter, lower);
        }
        p->restore();
    }
};
class LunarPicker final : public QToolButton {
public:
    QMenu *popup;
    LunarGrid *grid;
    explicit LunarPicker(QWidget *parent)
        : QToolButton(parent), popup(new QMenu(this)), grid(new LunarGrid(popup)) {
        setPopupMode(InstantPopup);
        auto action = new QWidgetAction(popup);
        action->setDefaultWidget(grid);
        grid->setMinimumSize(290, 250);
        popup->addAction(action);
        setMenu(popup);
        QObject::connect(grid, &QCalendarWidget::selectionChanged, this, [this] { refresh(); });
        QObject::connect(grid, &QCalendarWidget::clicked, popup, &QMenu::hide);
    }
    void refresh() {
        auto day = grid->selectedDate();
        setText(calendarInfo(day).format(day, grid->pattern));
    }
};
QCalendarWidget *gridOf(QObject *obj) {
    if (auto picker = dynamic_cast<LunarPicker *>(obj))
        return picker->grid;
    return qobject_cast<QCalendarWidget *>(obj);
}
QDate asDate(const QString &value) {
    auto d = parseDate(value).date();
    if (d.isValid())
        return d;
    bool ok;
    auto x = value.toDouble(&ok);
    return ok ? civil(x).date() : QDate{};
}
} // namespace
QWidget *makeDateControl(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    auto initial = [&](const QString &key) {
        auto v = settings[key];
        auto date = v.isDouble() ? civil(v.toDouble()).date() : asDate(v.toString());
        return date.isValid() ? date : QDate::currentDate();
    };
    if (kind == "日期框") {
        auto box = new QDateEdit(initial("今天"), parent);
        box->setCalendarPopup(true);
        box->setDateRange(QDate(100, 1, 1), QDate(9999, 12, 31));
        box->setDisplayFormat("yyyy年M月d日");
        return box;
    }
    if (kind == "月历") {
        auto box = new QCalendarWidget(parent);
        box->setSelectedDate(initial("今天"));
        return box;
    }
    if (kind == "农历月历" || kind == "农历日期框") {
        auto picker = kind == "农历日期框" ? new LunarPicker(parent) : nullptr;
        auto grid = picker ? picker->grid : new LunarGrid(parent);
        grid->setSelectedDate(initial("公历日期"));
        grid->pattern = settings["格式化文本"].toString();
        grid->view = settings["主视图"].toInt();
        grid->setNavigationBarVisible(settings["是否显示表头"].toBool(true));
        if (picker) {
            picker->refresh();
            return picker;
        }
        return grid;
    }
    return nullptr;
}
std::optional<QString> readDateControl(QObject *obj, const QString &key) {
    auto box = qobject_cast<QDateEdit *>(obj);
    auto grid = gridOf(obj);
    if (!box && !grid)
        return {};
    auto date = box ? box->date() : grid->selectedDate();
    if (key == "公历日期" || key == "今天" || key == "首选择日" || key == "尾选择日")
        return dateText(civil(date));
    if (key == "最小日期")
        return dateText(civil(box ? box->minimumDate() : grid->minimumDate()));
    if (key == "最大日期")
        return dateText(civil(box ? box->maximumDate() : grid->maximumDate()));
    auto lunar = dynamic_cast<LunarGrid *>(grid);
    if (!lunar)
        return {};
    auto d = calendarInfo(date);
    if (key == "农历年")
        return QString::number(d.year);
    if (key == "农历月")
        return QString::number(d.month);
    if (key == "农历日")
        return QString::number(d.day);
    if (key == "是否闰月")
        return QString(d.extra ? "真" : "假");
    if (key == "主视图")
        return QString::number(lunar->view);
    if (key == "农历年份")
        return d.lunarYear;
    if (key == "农历月份")
        return d.lunarMonth;
    if (key == "农历日份")
        return d.lunarDay;
    if (key == "属相")
        return d.animal;
    if (key == "节气")
        return d.term;
    if (key == "星期")
        return QString::number(date.dayOfWeek());
    if (key == "农历本月天数")
        return QString::number(d.monthDays);
    if (key == "农历本年天数")
        return QString::number(d.yearDays);
    if (key == "格式化文本")
        return lunar->pattern;
    if (key == "日期文本" || key == "显示文本")
        return d.format(date, lunar->pattern);
    if (key == "是否显示表头")
        return QString(lunar->isNavigationBarVisible() ? "真" : "假");
    return {};
}
bool writeDateControl(QObject *obj, const QString &key, const QString &value) {
    auto box = qobject_cast<QDateEdit *>(obj);
    auto grid = gridOf(obj);
    if (!box && !grid)
        return false;
    if (key == "公历日期" || key == "今天" || key == "首选择日" || key == "尾选择日") {
        auto date = asDate(value);
        if (date.isValid()) {
            if (box)
                box->setDate(date);
            else
                grid->setSelectedDate(date);
        }
    } else if (key == "最小日期" || key == "最大日期") {
        auto date = asDate(value);
        if (key == "最小日期") {
            if (box)
                box->setMinimumDate(date);
            else
                grid->setMinimumDate(date);
        } else {
            if (box)
                box->setMaximumDate(date);
            else
                grid->setMaximumDate(date);
        }
    } else if (auto lunar = dynamic_cast<LunarGrid *>(grid)) {
        bool yes = value == "真" || value.toInt() != 0;
        if (key == "主视图") {
            lunar->view = value.toInt();
            lunar->update();
        } else if (key == "是否显示表头")
            lunar->setNavigationBarVisible(yes);
        else if (key == "格式化文本") {
            lunar->pattern = value;
            if (auto picker = dynamic_cast<LunarPicker *>(obj))
                picker->refresh();
        } else {
            auto d = calendarInfo(lunar->selectedDate());
            if (key == "农历年")
                d.year = value.toInt();
            else if (key == "农历月")
                d.month = value.toInt();
            else if (key == "农历日")
                d.day = value.toInt();
            else if (key == "是否闰月")
                d.extra = yes;
            else
                return false;
            changeDate(obj, 0, d.year, d.month, d.day, d.extra);
        }
    } else
        return false;
    return true;
}
bool bindDateControl(QObject *obj, const QString &key, EventHandler event) {
    auto handler = [event] {
        event(nullptr);
    };
    if (auto picker = dynamic_cast<LunarPicker *>(obj)) {
        if (key == "选择窗口打开") {
            QObject::connect(picker->popup, &QMenu::aboutToShow, handler);
            return true;
        }
        if (key == "选择窗口关闭") {
            QObject::connect(picker->popup, &QMenu::aboutToHide, handler);
            return true;
        }
    }
    if (auto grid = gridOf(obj)) {
        if (key == "日期被改变" || key == "选择日期被改变") {
            QObject::connect(grid, &QCalendarWidget::selectionChanged, handler);
            return true;
        }
        if (key == "日期被选择") {
            QObject::connect(grid, &QCalendarWidget::clicked, handler);
            return true;
        }
        if (key == "日期被悬停" || key == "日期被右击") {
            auto table = grid->findChild<QTableView *>();
            if (!table)
                return false;
            auto trigger = [grid, event](const QModelIndex &index) {
                if (!index.isValid())
                    return;
                QDate first(grid->yearShown(), grid->monthShown(), 1);
                int start = (first.dayOfWeek() + 7 - grid->firstDayOfWeek()) % 7;
                auto row =
                    index.row() - (grid->horizontalHeaderFormat() != QCalendarWidget::NoHorizontalHeader);
                auto col =
                    index.column() - (grid->verticalHeaderFormat() != QCalendarWidget::NoVerticalHeader);
                if (row < 0 || col < 0)
                    return;
                auto day = first.addDays(row * 7 + col - (start ? start : 7));
                auto d = calendarInfo(day);
                if (!d.year)
                    return;
                QVariantList fields{d.year, d.month, d.day, d.extra};
                event(&fields);
            };
            if (key == "日期被悬停") {
                table->setMouseTracking(true);
                QObject::connect(table, &QAbstractItemView::entered, grid, trigger);
            } else {
                table->setContextMenuPolicy(Qt::CustomContextMenu);
                QObject::connect(table, &QWidget::customContextMenuRequested, grid,
                                 [table, trigger](QPoint pos) { trigger(table->indexAt(pos)); });
            }
            return true;
        }
    }
    if (auto box = qobject_cast<QDateEdit *>(obj); box && key == "选择日期被改变") {
        QObject::connect(box, &QDateEdit::dateChanged, handler);
        return true;
    }
    return false;
}
bool changeDate(QObject *obj, int command, int year, int month, int day, int extra) {
    auto grid = gridOf(obj);
    if (!grid)
        return false;
    if (command == 3 || command == 4) {
        auto picker = dynamic_cast<LunarPicker *>(obj);
        if (!picker)
            return false;
        if (command == 3)
            picker->popup->popup(picker->mapToGlobal(QPoint(0, picker->height())));
        else
            picker->popup->hide();
        return true;
    }
    auto next = command == 0   ? fromLunar(year, month, day, extra)
                : command == 1 ? QDate(year, month, day)
                               : grid->selectedDate().addDays(year);
    if (!next.isValid() || next < grid->minimumDate() || next > grid->maximumDate())
        return false;
    grid->setSelectedDate(next);
    return true;
}
} // namespace e::rt
