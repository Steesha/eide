#include "vclbase.hpp"
#include "drawing.hpp"
#include "images.hpp"
#include "../rt.hpp"
#include <QtEndian>
#include <memory>

namespace e::rt {
namespace {
int number(const QVariantList &args, int i, int fallback = 0) {
    auto v = args.value(i);
    return v.isValid() ? v.toInt() : fallback;
}
QStringList lines(QString value) {
    value.replace("\r\n", "\n").replace('\r', '\n');
    if (value.endsWith('\n'))
        value.chop(1);
    return value.isEmpty() ? QStringList{} : value.split('\n');
}
QColor color(int value, QPalette::ColorRole fallback) {
    const auto &palette = QApplication::palette();
    if (value >= 0)
        return rgbOf(value);
    switch (value & 255) {
        case 5:
            return palette.color(QPalette::Base);
        case 8:
            return palette.color(QPalette::Text);
        case 13:
            return palette.color(QPalette::Highlight);
        case 14:
            return palette.color(QPalette::HighlightedText);
        case 15:
            return palette.color(QPalette::Button);
        default:
            return palette.color(fallback);
    }
}
// VCLBase v1 stores little-endian DWORDs, length-prefixed ANSI strings
// and image bytes, and fixed-size LOGFONTA records. Ignore a truncated
// block as a whole so it cannot shift later fields into unrelated properties.
QVariantMap legacy(int type, const QJsonObject &settings) {
    auto bytes = QByteArray::fromBase64(settings["原属性"].toString().toLatin1());
    int pos = 0;
    bool valid = true;
    auto word = [&] {
        if (bytes.size() - pos < 4) {
            valid = false;
            return 0;
        }
        int value = qFromLittleEndian<qint32>(bytes.constData() + pos);
        pos += 4;
        return value;
    };
    auto data = [&](int size) {
        if (size < 0 || size > bytes.size() - pos) {
            valid = false;
            return QByteArray{};
        }
        auto value = bytes.mid(pos, size);
        pos += size;
        return value;
    };
    QVariantMap values;
    auto text = [&](const char *name) {
        values[name] = decode(data(word())).section(QChar::Null, 0, 0);
    };
    auto words = [&](std::initializer_list<const char *> names) {
        for (auto name : names)
            values[name] = word();
    };
    auto picture = [&](const char *name) {
        values[name] = data(word());
    };
    if (word() != 1)
        return {};
    switch (type) {
        case 2:
            words({"底色"});
            break;
        case 3:
            words({"边框", "底色"});
            picture("底图");
            words({"底图方式", "对齐"});
            break;
        case 6:
            words({"颜色"});
            break;
        case 7:
            text("寻找文本");
            words({"向下查找", "全字匹配", "区分大小写", "禁止查找方向", "禁止全字匹配", "禁止区分大小写",
                   "隐藏查找方向", "隐藏全字匹配", "隐藏区分大小写", "继续查找"});
            break;
        case 9:
            text("掩码");
            words({"底色"});
            if (auto edges = data(1); !edges.isEmpty()) {
                values["右边"] = bool(edges.front() & 4);
                values["底边"] = bool(edges.front() & 8);
            }
            words({"边框", "英文大小写", "只读"});
            text("内容");
            values["字体"] = data(60);
            words({"文本颜色"});
            break;
        case 10:
            picture("图片");
            words({"类型", "图片位置", "边距", "图片数量", "间距"});
            text("标题");
            values["字体"] = data(60);
            break;
        case 15:
            text("文件名");
            text("过滤器");
            words({"初始过滤器"});
            text("初始目录");
            text("默认文件后缀");
            words({"创建时提示", "文件必须存在", "目录必须存在"});
            break;
        case 16:
            words({"边框", "显示横向滚动条", "横向滚动条尺寸", "横向滚动条位置", "显示纵向滚动条",
                   "纵向滚动条尺寸", "纵向滚动条位置", "底色", "自动调整滚动条", "自动调整尺寸"});
            break;
        case 18:
            words({"对齐", "斜边", "底色", "最小尺寸", "自动吸附", "移动时显示方式"});
            break;
        case 19:
            text("标识文本");
            break;
        case 20:
            text("标题");
            values["标题字体"] = data(60);
            words({"标题颜色"});
            picture("图片1");
            picture("图片2");
            words({"图片位置", "边距", "间距"});
            break;
    }
    return valid ? values : QVariantMap{};
}
class VclState : public VclProperties {
protected:
    VclState(int id, const QJsonObject &settings)
        : VclProperties(id, vcl::definitions().at(id), settings, legacy(id, settings)) {}
};

class Editor final : public QWidget, public VclState {
    QLineEdit *edit;
    QLabel *label;
    QString output() const {
        auto value = edit->text();
        auto mask = strVal("掩码");
        if (mask.isEmpty() || mask.section(';', 1, 1) != "0")
            return value;
        QString content, pattern = edit->inputMask().section(';', 0, 0);
        auto display = edit->displayText();
        auto placeholder = edit->inputMask().section(';', 1, 1);
        for (int i = 0, n = 0; i < pattern.size() && n < display.size(); ++i) {
            auto c = pattern.at(i);
            if (c == '\\') {
                ++i;
                ++n;
                continue;
            }
            if (c == '<' || c == '>' || c == '!')
                continue;
            if (QString("AaNnXx09#").contains(c) && display.at(n) != placeholder)
                content += display.at(n);
            ++n;
        }
        return content;
    }
    void layoutEditor() {
        auto r = rect();
        if (label) {
            auto size = label->sizeHint();
            switch (num("标题位置")) {
                case 1:
                    label->setGeometry(0, height() - size.height(), width(), size.height());
                    r.setBottom(label->y() - 2);
                    break;
                case 2:
                    label->setGeometry(0, 0, size.width(), height());
                    r.setLeft(size.width() + 3);
                    break;
                case 3:
                    label->setGeometry(width() - size.width(), 0, size.width(), height());
                    r.setRight(label->x() - 3);
                    break;
                default:
                    label->setGeometry(0, 0, width(), size.height());
                    r.setTop(size.height() + 2);
                    break;
            }
        }
        edit->setGeometry(r);
    }
    void resizeEvent(QResizeEvent *) override { layoutEditor(); }
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (obj == label) {
            if (event->type() == QEvent::MouseButtonPress) {
                edit->setFocus();
                fire("标签被单击");
            }
            if (event->type() == QEvent::MouseButtonDblClick)
                fire("标签被双击");
        } else if (obj == edit) {
            if (type == 8 && event->type() == QEvent::MouseButtonDblClick)
                fire("编辑框被双击");
            if (type == 9 && event->type() == QEvent::KeyPress) {
                auto key = static_cast<QKeyEvent *>(event);
                if (!key->text().isEmpty() && !edit->isReadOnly())
                    fire("数据被录入", {virtualKey(key->key())});
            }
        }
        return QWidget::eventFilter(obj, event);
    }
    QVariant get(const QString &key) const override {
        if (key == "内容")
            return output();
        return VclState::get(key);
    }
    void changed(const QString &key) override {
        if (key.isEmpty() || key == "掩码")
            edit->setInputMask(vclInputMask(strVal("掩码")));
        if (key.isEmpty() || key == "内容") {
            auto value = strVal("内容");
            // Legacy designers save the unfilled mask as spaces and literal
            // punctuation. Feeding it back as keystrokes duplicates delimiters.
            if (key.isEmpty() && type == 9 && !edit->inputMask().isEmpty()) {
                auto placeholder = edit->inputMask().section(';', 1, 1);
                if (!placeholder.isEmpty() && value == edit->displayText().replace(placeholder, " "))
                    value.clear();
            }
            edit->setText(value);
        }
        if (key.isEmpty() || key == "最大长度") {
            int limit = qBound(0, num("最大长度"), 1 << 20);
            if (type == 8)
                edit->setMaxLength(limit ? limit : 32767);
        }
        edit->setReadOnly(yes("只读"));
        edit->setFrame(num("边框") != 0);
        edit->setFont(logFont(blob("字体"), font()));
        auto p = edit->palette();
        p.setColor(QPalette::Base, color(num(type == 8 ? "背景颜色" : "底色"), QPalette::Base));
        p.setColor(QPalette::Text, color(num("文本颜色"), QPalette::Text));
        edit->setPalette(p);
        if (label) {
            label->setText(strVal("标题内容").isEmpty() ? strVal("标题") : strVal("标题内容"));
            label->setFont(logFont(blob("标题字体"), font()));
            auto q = label->palette();
            q.setColor(QPalette::WindowText, color(num("标题文本颜色"), QPalette::WindowText));
            q.setColor(QPalette::Window, color(num("标题背景颜色"), QPalette::Window));
            label->setPalette(q);
            label->setAutoFillBackground(true);
            label->setToolTip(yes("是否启用标题提示") ? strVal("标题提示文本") : QString{});
            edit->setToolTip(yes("是否启用提示") ? strVal("提示文本") : QString{});
        }
        layoutEditor();
    }

public:
    Editor(int id, const QJsonObject &settings, QWidget *parent)
        : QWidget(parent), VclState(id, settings), edit(new QLineEdit(this)),
          label(id == 8 ? new QLabel(this) : nullptr) {
        setFocusProxy(edit);
        if (label) {
            label->setTextFormat(Qt::PlainText);
            label->installEventFilter(this);
        }
        edit->installEventFilter(this);
        changed({});
        connect(edit, &QLineEdit::inputRejected, this, [this] {
            if (type == 9)
                fire("数据格式错误");
        });
        connect(edit, &QLineEdit::textChanged, this, [this](const QString &s) {
            auto transformed = num("英文大小写") == 1   ? s.toUpper()
                               : num("英文大小写") == 2 ? s.toLower()
                                                        : s;
            if (transformed != s) {
                QSignalBlocker block(edit);
                auto pos = edit->cursorPosition();
                edit->setText(transformed);
                edit->setCursorPosition(pos);
            }
            props["内容"] = output();
            fire(type == 8 ? "内容被修改" : "数据被修改");
        });
    }
};

class ComboDelegate final : public QStyledItemDelegate {
public:
    explicit ComboDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override {
        auto o = option;
        o.rect.adjust(qBound(0, index.data(Qt::UserRole).toList().value(3).toInt(), 64) * 10, 0, 0, 0);
        QStyledItemDelegate::paint(p, o, index);
    }
};
class Combo final : public QComboBox, public VclState {
    QVector<QPixmap> pictures;
    QCompleter *suggestions = nullptr;
    void updateItem(int index, const QVariantList &row) {
        setItemData(index, row);
        setItemText(index, row.value(0).toString());
        QIcon icon;
        auto normal = row.value(1).toInt(), selected = row.value(2).toInt();
        if (normal >= 0 && normal < pictures.size())
            icon.addPixmap(pictures.at(normal));
        if (selected >= 0 && selected < pictures.size())
            icon.addPixmap(pictures.at(selected), QIcon::Selected);
        setItemIcon(index, icon);
    }
    int selection() const {
        auto line = lineEdit();
        if (!line)
            return 0;
        return line->hasSelectedText() ? line->selectionStart() : line->cursorPosition();
    }
    QVariant get(const QString &key) const override {
        if (key == "内容")
            return currentText();
        if (key == "现行选中项")
            return currentIndex();
        if (key == "已下拉")
            return view()->isVisible();
        if (key == "编辑框起始选择位置")
            return selection();
        if (key == "编辑框被选择字符数")
            return lineEdit() ? lineEdit()->selectedText().size() : 0;
        return VclState::get(key);
    }
    void changed(const QString &key) override {
        if (key == "现行选中项") {
            setCurrentIndex(num(key));
            return;
        }
        if (key == "内容") {
            setCurrentText(strVal(key));
            return;
        }
        if (key == "已下拉") {
            if (yes(key))
                showPopup();
            else
                hidePopup();
            return;
        }
        if (key == "编辑框起始选择位置" || key == "编辑框被选择字符数") {
            if (!lineEdit())
                return;
            int at =
                qBound(0, key == "编辑框起始选择位置" ? num(key) : selection(), lineEdit()->text().size());
            int length =
                qBound(0, key == "编辑框被选择字符数" ? num(key) : lineEdit()->selectedText().size(),
                       lineEdit()->text().size() - at);
            lineEdit()->setSelection(at, length);
            return;
        }
        if (key.isEmpty() || key == "图片组") {
            pictures = imageList(blob("图片组"));
            for (int i = 0; i < count(); ++i)
                updateItem(i, itemData(i).toList());
        }
        if (key.isEmpty() || key == "类型") {
            auto existing = currentText();
            setEditable(num("类型") != 2);
            if (auto edit = lineEdit()) {
                edit->installEventFilter(this);
                edit->setText(key.isEmpty() ? strVal("内容") : existing);
            }
        }
        setMaxVisibleItems(qBound(1, num("下拉列表项目数"), 256));
        setInsertPolicy(yes("自动添加") ? InsertAtBottom : NoInsert);
        if (lineEdit()) {
            auto limit = qBound(0, num("编辑框最大允许长度"), 1 << 20);
            lineEdit()->setMaxLength(limit ? limit : 32767);
            if (yes("自动补全") || yes("显示建议")) {
                if (!suggestions) {
                    suggestions = new QCompleter(model(), this);
                    suggestions->setCaseSensitivity(Qt::CaseInsensitive);
                }
                suggestions->setCompletionMode(yes("显示建议") ? QCompleter::PopupCompletion
                                                               : QCompleter::InlineCompletion);
                suggestions->setFilterMode(yes("建议搜索") && !yes("过滤前缀") ? Qt::MatchContains
                                                                               : Qt::MatchStartsWith);
                setCompleter(suggestions);
            } else
                setCompleter(nullptr);
        }
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == lineEdit()) {
            if (event->type() == QEvent::FocusIn)
                fire("开始编辑");
            if (event->type() == QEvent::FocusOut)
                fire("结束编辑");
            if (event->type() == QEvent::KeyPress && completer()) {
                auto key = static_cast<QKeyEvent *>(event)->key();
                if ((key == Qt::Key_Tab && yes("使用Tab键")) ||
                    ((key == Qt::Key_Down || key == Qt::Key_Up) && yes("上下箭头键显示建议"))) {
                    completer()->complete();
                    return true;
                }
            }
        }
        return QComboBox::eventFilter(object, event);
    }
    void showPopup() override {
        fire("将弹出列表");
        QComboBox::showPopup();
    }

public:
    Combo(const QJsonObject &settings, QWidget *parent) : QComboBox(parent), VclState(5, settings) {
        setItemDelegate(new ComboDelegate(this));
        changed({});
        connect(this, &QComboBox::editTextChanged, this, [this] { fire("编辑内容被改变"); });
        connect(this, qOverload<int>(&QComboBox::activated), this, [this](int i) {
            if (i >= 0 && !itemData(i).isValid())
                setItemData(i, QVariantList{itemText(i), -1, -1, 0, 0});
            fire("列表项被选择", {i});
        });
    }
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        int i = number(args, 0);
        if (op == 8)
            return count();
        if (op == 5) {
            if (count() >= 65536)
                return false;
            QVariantList data{args.value(0).toString(), number(args, 1, -1), number(args, 2, -1),
                              number(args, 3), number(args, 4)};
            auto index = count();
            addItem(data.first().toString(), data);
            updateItem(index, data);
            return true;
        }
        bool valid = i >= 0 && i < count();
        auto data = valid ? itemData(i).toList() : QVariantList{};
        if (data.size() != 5)
            data = QVariantList{valid ? itemText(i) : QString{}, -1, -1, 0, 0};
        if (op == 6) {
            data.prepend(valid);
            return QVariant(data);
        }
        if (op == 7) {
            if (!valid)
                return false;
            for (int n = 0; n < data.size(); ++n)
                if (args.value(n + 1).isValid())
                    data[n] = args.at(n + 1);
            updateItem(i, data);
            return true;
        }
        return std::nullopt;
    }
};

class Radios final : public QGroupBox, public VclState {
    QButtonGroup *group = new QButtonGroup(this);
    QGridLayout *grid = new QGridLayout(this);
    void setIndex(int index) {
        auto before = group->checkedId();
        if (index == -1 && group->checkedButton()) {
            group->setExclusive(false);
            group->checkedButton()->setChecked(false);
            group->setExclusive(true);
        } else if (auto button = group->button(index))
            button->setChecked(true);
        props["现行选中项"] = group->checkedId();
        if (before != group->checkedId())
            fire("选中项被改变", {group->checkedId()});
    }
    void changed(const QString &key) override {
        if (key.isEmpty() || key == "单选项" || key == "列数") {
            auto choices = lines(strVal("单选项")).mid(0, 4096);
            int columns = qBound(1, num("列数"), 64),
                rows = qMax(1, (choices.size() + columns - 1) / columns);
            qDeleteAll(group->buttons());
            for (int i = 0; i < choices.size(); ++i) {
                auto r = new QRadioButton(choices.at(i), this);
                group->addButton(r, i);
                grid->addWidget(r, i % rows, i / rows);
            }
            setIndex(num("现行选中项"));
        } else if (key == "现行选中项")
            setIndex(num(key));
        setTitle(strVal("标题"));
        setFlat(!yes("立体边框"));
        setFont(logFont(blob("字体"), font()));
        auto p = palette();
        p.setColor(QPalette::Window, color(num("底色"), QPalette::Window));
        setPalette(p);
        setAutoFillBackground(true);
    }

public:
    Radios(const QJsonObject &settings, QWidget *parent) : QGroupBox(parent), VclState(11, settings) {
        changed({});
        connect(group, &QButtonGroup::idClicked, this, [this](int index) {
            if (index == num("现行选中项"))
                return;
            props["现行选中项"] = index;
            fire("选中项被改变", {index});
        });
    }
};

class PictureButton final : public QPushButton, public VclState {
    QMovie *movies[2] = {};
    QPixmap pictures[2];
    int active() const {
        return (underMouse() || isDown()) && (movies[1] || !pictures[1].isNull()) ? 1 : 0;
    }
    void updateMovie() {
        for (int i = 0; i < 2; ++i)
            if (auto movie = movies[i]) {
                if (i == active() && isVisible() && isEnabled()) {
                    if (movie->state() == QMovie::Paused)
                        movie->setPaused(false);
                    else if (movie->state() == QMovie::NotRunning)
                        movie->start();
                } else if (movie->state() == QMovie::Running)
                    movie->setPaused(true);
            }
        update();
    }
    void load(int index, const QByteArray &bytes) {
        delete movies[index];
        movies[index] = nullptr;
        pictures[index] = {};
        if (bytes.isEmpty())
            return;
        if (type == 20 && bytes.startsWith("GIF8") && bytes.size() >= 10) {
            auto width = qFromLittleEndian<quint16>(bytes.constData() + 6);
            auto height = qFromLittleEndian<quint16>(bytes.constData() + 8);
            if (!width || !height || qint64(width) * height > 16000000)
                return;
            auto movie = new QMovie(this);
            auto device = new QBuffer(movie);
            device->setData(bytes);
            device->open(QIODevice::ReadOnly);
            movie->setDevice(device);
            movie->setFormat("gif");
            movie->setCacheMode(QMovie::CacheNone);
            connect(movie, &QMovie::frameChanged, this, [this] { update(); });
            if (movie->isValid()) {
                movies[index] = movie;
                movie->jumpToFrame(0);
                return;
            }
            delete movie;
        }
        pictures[index] = QPixmap::fromImage(decodeImage(bytes));
    }
    void changed(const QString &key) override {
        if (type == 20) {
            if (key.isEmpty() || key == "图片1")
                load(0, blob("图片1"));
            if (key.isEmpty() || key == "图片2")
                load(1, blob("图片2"));
        } else if (key.isEmpty() || key == "图片")
            load(0, blob("图片"));
        setFont(logFont(blob(type == 20 ? "标题字体" : "字体"), font()));
        setText(strVal("标题"));
        updateMovie();
    }
    void showEvent(QShowEvent *event) override {
        QPushButton::showEvent(event);
        updateMovie();
    }
    void hideEvent(QHideEvent *event) override {
        QPushButton::hideEvent(event);
        updateMovie();
    }
    void enterEvent(QEvent *event) override {
        QPushButton::enterEvent(event);
        updateMovie();
    }
    void leaveEvent(QEvent *event) override {
        QPushButton::leaveEvent(event);
        updateMovie();
    }
    void changeEvent(QEvent *event) override {
        QPushButton::changeEvent(event);
        if (event->type() == QEvent::EnabledChange)
            updateMovie();
    }
    QPixmap picture() const {
        int index = active();
        auto pix = movies[index] ? movies[index]->currentPixmap() : pictures[index];
        if (type == 10 && pix.isNull()) {
            const QStyle::StandardPixmap builtin[] = {
                QStyle::SP_DialogOkButton,   QStyle::SP_DialogCancelButton, QStyle::SP_DialogHelpButton,
                QStyle::SP_DialogYesButton,  QStyle::SP_DialogNoButton,     QStyle::SP_DialogCloseButton,
                QStyle::SP_BrowserStop,      QStyle::SP_BrowserReload,      QStyle::SP_DialogDiscardButton,
                QStyle::SP_DialogApplyButton};
            auto icon = num("类型");
            if (icon > 0 && icon <= int(std::size(builtin)))
                pix = style()->standardIcon(builtin[icon - 1]).pixmap(16, 16);
        } else if (type == 10 && !pix.isNull()) {
            int n = qBound(1, num("图片数量"), 4);
            if (n > 1 && pix.width() % n == 0) {
                int frame = !isEnabled() ? 1 : isDown() && n >= 3 ? 2 : isChecked() && n >= 4 ? 3 : 0;
                int w = pix.width() / n;
                pix = pix.copy(frame * w, 0, w, pix.height());
            }
        }
        return pix;
    }
    void paintEvent(QPaintEvent *) override {
        QStylePainter painter(this);
        QStyleOptionButton option;
        initStyleOption(&option);
        option.text.clear();
        painter.drawControl(QStyle::CE_PushButton, option);
        auto area =
            style()->subElementRect(QStyle::SE_PushButtonContents, &option, this).adjusted(2, 1, -2, -1);
        if (area.isEmpty())
            return;
        if (isDown())
            area.translate(1, 1);
        int side = qBound(0, num("图片位置"), 3);
        bool vertical = side >= 2;
        auto pix = picture();
        int spacing = (pix.isNull() || text().isEmpty()) ? 0 : qBound(0, num("间距"), 4096);
        int margin = qBound(-1, num("边距"), 4096);
        QSize size = area.size();
        int label = 0;
        if (!text().isEmpty())
            label = vertical ? fontMetrics().height() : fontMetrics().horizontalAdvance(text());
        if (vertical)
            size.rheight() -= label + spacing;
        else
            size.rwidth() -= label + spacing;
        if (size.isEmpty())
            pix = {};
        else if (pix.width() > size.width() || pix.height() > size.height())
            pix = pix.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        auto extent = vertical ? pix.height() : pix.width();
        auto available = vertical ? area.height() : area.width();
        int begin = margin < 0 ? qMax(0, (available - extent - spacing - label) / 2) : margin;
        if (side == 1 || side == 3)
            begin = available - begin - extent;
        if (!pix.isNull()) {
            auto rect = QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, pix.size(), area);
            if (vertical)
                rect.moveTop(area.top() + begin);
            else
                rect.moveLeft(area.left() + begin);
            painter.drawPixmap(rect, pix);
            switch (side) {
                case 0:
                    area.setLeft(rect.right() + spacing + 1);
                    break;
                case 1:
                    area.setRight(rect.left() - spacing - 1);
                    break;
                case 2:
                    area.setTop(rect.bottom() + spacing + 1);
                    break;
                case 3:
                    area.setBottom(rect.top() - spacing - 1);
                    break;
            }
        }
        if (area.isEmpty())
            return;
        if (type == 20)
            option.palette.setColor(QPalette::ButtonText, color(num("标题颜色"), QPalette::ButtonText));
        int alignment = Qt::AlignCenter;
        if (!pix.isNull() && margin < 0) {
            if (side == 0)
                alignment = Qt::AlignVCenter | Qt::AlignLeft;
            if (side == 1)
                alignment = Qt::AlignVCenter | Qt::AlignRight;
            if (side == 2)
                alignment = Qt::AlignHCenter | Qt::AlignTop;
            if (side == 3)
                alignment = Qt::AlignHCenter | Qt::AlignBottom;
        }
        style()->drawItemText(&painter, area, alignment, option.palette, isEnabled(),
                              fontMetrics().elidedText(text(), Qt::ElideRight, area.width()),
                              QPalette::ButtonText);
    }

public:
    PictureButton(int id, const QJsonObject &settings, QWidget *parent)
        : QPushButton(parent), VclState(id, settings) {
        changed({});
        connect(this, &QPushButton::clicked, this, [this] { fire("被单击"); });
    }
};

class Hotkey final : public QLineEdit, public VclState {
    void changed(const QString &key) override {
        int flags = num("功能键") & 7, keyCode = num("键");
        QStringList parts;
        if (flags & 1)
            parts << "Ctrl";
        if (flags & 2)
            parts << "Shift";
        if (flags & 4)
            parts << "Alt";
        if (keyCode >= 112 && keyCode <= 135)
            parts << "F" + QString::number(keyCode - 111);
        else if (keyCode >= 32 && keyCode < 127)
            parts << QString(QChar(keyCode));
        else if (keyCode)
            parts << QString::number(keyCode);
        setText(parts.join(" + "));
        if (key == "键" || key == "功能键")
            fire("热键被改变");
    }
    // This is a focus-local editor for key combinations. It never installs
    // a system-wide hotkey or observes keys typed into any other widget.
    void keyPressEvent(QKeyEvent *event) override {
        if (event->isAutoRepeat())
            return;
        auto k = event->key();
        if (k == Qt::Key_Control || k == Qt::Key_Shift || k == Qt::Key_Alt || k == Qt::Key_Meta)
            return;
        auto modifiers = event->modifiers();
        int flags = (modifiers.testFlag(Qt::ControlModifier) ? 1 : 0) |
                    (modifiers.testFlag(Qt::ShiftModifier) ? 2 : 0) |
                    (modifiers.testFlag(Qt::AltModifier) ? 4 : 0);
        const char *const blocked[] = {
            "屏蔽非功能键", "屏蔽Ctrl键",      "屏蔽Shift键",      "屏蔽Ctrl和Shift键",
            "屏蔽Alt键",    "屏蔽Ctrl和Alt键", "屏蔽Alt和Shift键", "屏蔽Ctrl和Alt和Shift键"};
        if (yes(blocked[flags])) {
            flags |= (yes("自动添加Ctrl键") ? 1 : 0) | (yes("自动添加Shift键") ? 2 : 0) |
                     (yes("自动添加Alt键") ? 4 : 0);
            if (yes(blocked[flags]))
                return;
        }
        int code = virtualKey(k);
        if (!flags && (k == Qt::Key_Backspace || k == Qt::Key_Delete))
            code = 0;
        if (code < 0 || code > 255 || (code == num("键") && flags == num("功能键")))
            return;
        props["键"] = code;
        props["功能键"] = flags;
        changed("键");
    }

public:
    Hotkey(const QJsonObject &settings, QWidget *parent) : QLineEdit(parent), VclState(14, settings) {
        setReadOnly(true);
        setAcceptDrops(false);
        changed({});
    }
};

class Dialog final : public QWidget, public VclState {
    QPointer<QDialog> find;
    QLineEdit *entry = nullptr;
    QCheckBox *whole = nullptr, *matchCase = nullptr;
    QGroupBox *direction = nullptr;
    QRadioButton *up = nullptr, *down = nullptr;
    QPushButton *next = nullptr;
    std::unique_ptr<QLockFile> instance;

    void syncFind() {
        if (!find)
            return;
        QSignalBlocker first(entry), second(whole), third(matchCase), fourth(down);
        entry->setText(strVal("寻找文本"));
        whole->setChecked(yes("全字匹配"));
        matchCase->setChecked(yes("区分大小写"));
        if (yes("向下查找"))
            down->setChecked(true);
        else
            up->setChecked(true);
        for (auto option : {std::pair<QWidget *, QString>{whole, "全字匹配"},
                            {matchCase, "区分大小写"},
                            {direction, "查找方向"}}) {
            option.first->setDisabled(yes("禁止" + option.second));
            option.first->setHidden(yes("隐藏" + option.second));
        }
        next->setEnabled(!entry->text().isEmpty());
    }
    bool findDialog() {
        if (find && find->isVisible()) {
            find->raise();
            entry->setFocus();
            return true;
        }
        if (!find) {
            find = new QDialog(this, Qt::Window);
            find->setWindowTitle("查找");
            auto layout = new QGridLayout(find);
            layout->addWidget(new QLabel("查找内容", find), 0, 0);
            entry = new QLineEdit(find);
            layout->addWidget(entry, 0, 1, 1, 2);
            whole = new QCheckBox("全字匹配", find);
            matchCase = new QCheckBox("区分大小写", find);
            layout->addWidget(whole, 1, 0, 1, 2);
            layout->addWidget(matchCase, 2, 0, 1, 2);
            direction = new QGroupBox("方向", find);
            auto options = new QHBoxLayout(direction);
            up = new QRadioButton("向上", direction);
            down = new QRadioButton("向下", direction);
            options->addWidget(up);
            options->addWidget(down);
            layout->addWidget(direction, 1, 2, 2, 1);
            next = new QPushButton("查找下一个", find);
            next->setDefault(true);
            auto close = new QPushButton("取消", find);
            layout->addWidget(next, 0, 3);
            layout->addWidget(close, 1, 3);
            connect(close, &QPushButton::clicked, find.data(), &QDialog::reject);
            connect(entry, &QLineEdit::textChanged, this, [this](const QString &text) {
                props["寻找文本"] = text;
                next->setEnabled(!text.isEmpty());
            });
            connect(whole, &QCheckBox::toggled, this, [this](bool value) { props["全字匹配"] = value; });
            connect(matchCase, &QCheckBox::toggled, this,
                    [this](bool value) { props["区分大小写"] = value; });
            connect(down, &QRadioButton::toggled, this, [this](bool value) { props["向下查找"] = value; });
            connect(next, &QPushButton::clicked, this, [this] {
                props["继续查找"] = true;
                fire("查找下一个");
            });
            connect(find.data(), &QDialog::finished, this, [this] {
                props["继续查找"] = false;
                fire("被关闭");
            });
        }
        syncFind();
        find->show();
        entry->setFocus();
        entry->selectAll();
        fire("被显示");
        return true;
    }
    bool chooseImage() {
        auto fields = strVal("过滤器").split('|');
        QStringList filters;
        for (int i = 0; i + 1 < fields.size(); i += 2) {
            auto pattern = fields.at(i + 1).trimmed().replace(';', ' ');
            if (pattern.isEmpty())
                continue;
            auto label = fields.at(i).trimmed();
            if (label.endsWith(')'))
                label = label.section('(', 0, 0).trimmed();
            filters << label + " (" + pattern + ")";
        }
        if (filters.isEmpty())
            filters << "图片文件 (*.png *.jpg *.jpeg *.gif *.bmp *.ico *.webp)" << "所有文件 (*)";
        QFileDialog dialog(window(), "打开图片", strVal("初始目录"));
        dialog.setFileMode(yes("文件必须存在") ? QFileDialog::ExistingFile : QFileDialog::AnyFile);
        dialog.setAcceptMode(QFileDialog::AcceptOpen);
        dialog.setNameFilters(filters);
        dialog.selectNameFilter(filters.at(qBound(0, num("初始过滤器"), filters.size() - 1)));
        dialog.setDefaultSuffix(strVal("默认文件后缀"));
        if (!strVal("文件名").isEmpty())
            dialog.selectFile(strVal("文件名"));
        if (dialog.exec() != QDialog::Accepted || dialog.selectedFiles().isEmpty())
            return false;
        auto path = dialog.selectedFiles().first();
        QFileInfo file(path);
        if (yes("目录必须存在") && !file.absoluteDir().exists())
            return false;
        if (!file.exists() && yes("创建时提示") &&
            QMessageBox::question(window(), "打开图片", "文件不存在，是否使用此文件名？") !=
                QMessageBox::Yes)
            return false;
        props["初始过滤器"] = filters.indexOf(dialog.selectedNameFilter());
        props["文件名"] = QDir::toNativeSeparators(path);
        return true;
    }
    void changed(const QString &key) override {
        if (type == 7)
            syncFind();
        if (type != 19 || (!key.isEmpty() && key != "标识文本"))
            return;
        auto token = strVal("标识文本");
        if (token.isEmpty()) {
            instance.reset();
            props["实例已存在"] = false;
            return;
        }
        QByteArray identity = QDir::homePath().toUtf8() + '\0' +
                              QCoreApplication::applicationFilePath().toUtf8() + '\0' + token.toUtf8();
        auto digest = QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex();
        auto lock = std::make_unique<QLockFile>(QDir::temp().filePath("ecc-instance-" + digest + ".lock"));
        lock->setStaleLockTime(0);
        instance.reset();
        bool acquired = lock->tryLock(0);
        props["实例已存在"] = !acquired && lock->error() == QLockFile::LockFailedError;
        if (acquired)
            instance = std::move(lock);
    }
    void setVisible(bool) override { QWidget::setVisible(false); }

public:
    Dialog(int id, const QJsonObject &settings, QWidget *parent) : QWidget(parent), VclState(id, settings) {
        changed({});
    }
    std::optional<QVariant> command(int op, const QVariantList &) override {
        if (type == 6 && op == 9) {
            auto selected =
                QColorDialog::getColor(color(num("颜色"), QPalette::Window), window(), "选择颜色");
            if (!selected.isValid())
                return false;
            props["颜色"] = colorOf(selected);
            return true;
        }
        if (type == 7 && op == 10)
            return findDialog();
        if (type == 7 && op == 11) {
            if (find && find->isVisible())
                find->reject();
            return QVariant{};
        }
        if (type == 15 && op == 34)
            return chooseImage();
        return std::nullopt;
    }
};

enum CellRole { Payload = Qt::UserRole + 1, EditKind, Choices, ReadOnly, Mask, Limit };
class GridDelegate final : public QStyledItemDelegate {
public:
    std::function<void(const QString &, QVariantList)> notify;
    std::function<QString(const QString &, const QModelIndex &, const QString &)> text;
    std::function<bool(const QModelIndex &, const QString &)> accept;
    std::function<bool(const QModelIndex &)> editable;
    std::function<void(QStyleOptionViewItem &, const QModelIndex &)> decorate;
    std::function<void(QPainter *, const QRect &, const QModelIndex &)> lines;
    int count = 8;
    explicit GridDelegate(QObject *parent) : QStyledItemDelegate(parent) {}
    QWidget *createEditor(QWidget *parent, const QStyleOptionViewItem &,
                          const QModelIndex &idx) const override {
        if (!editable(idx))
            return nullptr;
        const auto position = QPersistentModelIndex(idx);
        auto invoke = [this, position](const QString &event, const QString &value) {
            if (position.isValid())
                notify(event, {position.row(), position.column(), value});
        };
        if (idx.data(EditKind).toInt() == 2 || !idx.data(Choices).toString().isEmpty()) {
            auto entries = text("列表被下拉", idx, idx.data(Choices).toString());
            if (!position.isValid())
                return nullptr;
            auto combo = new QComboBox(parent);
            combo->setMaxVisibleItems(count);
            combo->setEditable(true);
            combo->addItems(e::rt::lines(entries).mid(0, 65536));
            connect(combo, &QComboBox::editTextChanged, combo,
                    [invoke](const QString &s) { invoke("文本正在被改变", s); });
            return combo;
        }
        auto editor = new QLineEdit(parent);
        auto mask = text("取掩码", idx, idx.data(Mask).toString());
        if (!mask.isEmpty())
            editor->setInputMask(vclInputMask(mask));
        else if (auto max = idx.data(Limit).toInt(); max > 0)
            editor->setMaxLength(qMin(max, 1 << 20));
        if (idx.data(EditKind).toInt() == 1) {
            auto button = editor->addAction(parent->style()->standardIcon(QStyle::SP_DialogOpenButton),
                                            QLineEdit::TrailingPosition);
            connect(button, &QAction::triggered, editor,
                    [invoke, editor] { invoke("编辑按钮被按下", editor->text()); });
        }
        connect(editor, &QLineEdit::textEdited, editor,
                [invoke](const QString &s) { invoke("文本正在被改变", s); });
        return editor;
    }
    void setEditorData(QWidget *editor, const QModelIndex &index) const override {
        auto shown = text("取文本", index, index.data().toString());
        if (auto combo = qobject_cast<QComboBox *>(editor)) {
            QSignalBlocker blocker(combo);
            combo->setCurrentText(shown);
            editor->setProperty("_vcl_initial", combo->currentText());
        } else if (auto edit = qobject_cast<QLineEdit *>(editor)) {
            edit->setText(shown);
            editor->setProperty("_vcl_initial", edit->text());
        }
    }
    void setModelData(QWidget *editor, QAbstractItemModel *model, const QModelIndex &index) const override {
        auto combo = qobject_cast<QComboBox *>(editor);
        auto edit = qobject_cast<QLineEdit *>(editor);
        if (!combo && !edit)
            return;
        auto value = combo ? combo->currentText() : edit->text();
        // A virtual display value returned by 取文本 must never replace the
        // stored key when the user only changes selection.
        if (value == editor->property("_vcl_initial").toString())
            return;
        QPersistentModelIndex current(index);
        if (accept(index, value) && current.isValid())
            model->setData(current, value);
    }
    void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &idx) const override {
        auto style = option;
        initStyleOption(&style, idx);
        decorate(style, idx);
        auto theme = option.widget ? option.widget->style() : QApplication::style();
        theme->drawControl(QStyle::CE_ItemViewItem, &style, p, option.widget);
        lines(p, option.rect, idx);
    }
};

class Grid final : public QTableWidget, public VclState {
    GridDelegate *delegate = new GridDelegate(this);
    bool keys;
    bool querying = false;
    struct Drag {
        QHeaderView *axis = nullptr;
        int section = 0, press = 0, initial = 0;
        bool resize = false;
    } drag;
    QString requested(const QString &event, int row, int column, const QString &fallback) {
        if (!keys || querying || !bound(event))
            return fallback;
        QScopedValueRollback<bool> guard(querying, true);
        if (event == "列表被下拉")
            return response(event, {content(row, 0)}, fallback);
        return response(event, {row, column}, fallback);
    }
    int header() const { return keys && yes("显示标题栏") ? 1 : 0; }
    int fixedRows() const { return keys ? header() : qBound(0, num("固定行数"), qMax(0, rowCount() - 1)); }
    int fixedCols() const { return qBound(0, num("固定列数"), qMax(0, columnCount() - 1)); }
    bool valid(int row, int column) const {
        return row >= 0 && column >= 0 && row < rowCount() && column < columnCount();
    }
    bool editable(int r, int c) const {
        if (!valid(r, c) || !yes("允许编辑") || r < fixedRows() || c < fixedCols())
            return false;
        if (!keys)
            return true;
        if (!c)
            return yes("可编辑键");
        return !dataAt(r, c, ReadOnly).toBool();
    }
    QVariant dataAt(int row, int column, int role = Qt::DisplayRole) const {
        auto cell = valid(row, column) ? item(row, column) : nullptr;
        return cell ? cell->data(role) : QVariant{};
    }
    QString content(int row, int column) const { return dataAt(row, column).toString(); }
    int findKey(const QString &name) const {
        if (name.isEmpty())
            return -1;
        for (int row = header(); row < rowCount(); ++row)
            if (content(row, 0) == name)
                return row;
        return -1;
    }
    bool differentKey(int row, const QString &name) const {
        if (!yes("键不可重复") || name.isEmpty())
            return true;
        auto existing = findKey(name);
        return existing < 0 || existing == row;
    }
    bool setDataAt(int row, int column, const QVariant &data, int role = Qt::DisplayRole) {
        if (!valid(row, column))
            return false;
        QSignalBlocker block(this);
        auto cell = item(row, column);
        if (!cell) {
            cell = new QTableWidgetItem;
            setItem(row, column, cell);
        }
        cell->setData(role, data);
        return true;
    }
    bool setTextAt(int row, int column, const QString &text) {
        if (!valid(row, column) || (keys && row >= header() && !column && !differentKey(row, text)))
            return false;
        auto before = content(row, column);
        if (!setDataAt(row, column, text))
            return false;
        if (keys && row >= header() && before != text) {
            fire("置文本", {row, column, text});
            fire("文本被改变");
        }
        return true;
    }
    void titles() {
        if (!keys || !header())
            return;
        auto names = lines(strVal("键值标题"));
        setDataAt(0, 0, names.value(0, "Key"));
        setDataAt(0, 1, names.value(1, "Value"));
    }
    QString pairs() const {
        QStringList entries;
        for (int r = header(); r < rowCount(); ++r) {
            auto key = content(r, 0), value = content(r, 1);
            if (!key.isEmpty() || !value.isEmpty())
                entries << key + "=" + value;
        }
        return entries.isEmpty() ? QString{} : entries.join("\r\n") + "\r\n";
    }
    void resetPairs(const QString &pairs) {
        auto entries = lines(pairs).mid(0, 65535);
        QSignalBlocker block(this);
        clearContents();
        setRowCount(header() + qMax(1, entries.size()));
        titles();
        int r = header();
        for (const auto &line : entries) {
            auto sep = line.indexOf('=');
            setDataAt(r, 0, sep < 0 ? line : line.left(sep));
            if (sep >= 0)
                setDataAt(r, 1, line.mid(sep + 1));
            ++r;
        }
        setCurrentCell(header(), 1);
    }
    int insertKey(const QString &name, const QString &value, bool append) {
        if (!keys || !differentKey(-1, name) || rowCount() >= 65536)
            return -1;
        int row = append ? rowCount() : qBound(header(), currentRow(), rowCount());
        bool empty =
            rowCount() == header() + 1 && content(header(), 0).isEmpty() && content(header(), 1).isEmpty();
        if (empty)
            row = header();
        else
            insertRow(row);
        setDataAt(row, 0, name);
        setDataAt(row, 1, value);
        setCurrentCell(row, 1);
        fire("文本被改变");
        return row;
    }
    bool removeKey(int row) {
        if (row < header() || row >= rowCount())
            return false;
        {
            QSignalBlocker blocker(this);
            removeRow(row);
            if (rowCount() == header())
                insertRow(header());
            setCurrentCell(qMin(row, rowCount() - 1), 1);
        }
        fire("行被删除", {row, row});
        return true;
    }
    void gridLines(QPainter *p, const QRect &area, const QModelIndex &idx) const {
        auto width = qBound(0, num("表格线宽度"), 16);
        if (width == 0)
            return;
        bool fixed = idx.row() < fixedRows() || idx.column() < fixedCols();
        p->save();
        p->setPen(QPen(palette().color(QPalette::Mid), width));
        if (yes(fixed ? "显示固定列表格线" : "显示纵向表格线"))
            p->drawLine(area.topRight(), area.bottomRight());
        if (yes(fixed ? "显示固定行表格线" : "显示横向表格线"))
            p->drawLine(area.bottomLeft(), area.bottomRight());
        p->restore();
    }
    int first(bool horizontal) const {
        auto bar = horizontal ? horizontalHeader() : verticalHeader();
        int n = horizontal ? fixedCols() : fixedRows();
        return qMax(n, bar->visualIndexAt(frozen(bar, n)));
    }
    static int frozen(QHeaderView *bar, int count) {
        return count > 0 ? bar->sectionPosition(bar->logicalIndex(count)) : 0;
    }
    int left() const { return frozen(horizontalHeader(), fixedCols()); }
    int top() const { return frozen(verticalHeader(), fixedRows()); }
    void scrollContentsBy(int dx, int dy) override {
        QTableWidget::scrollContentsBy(dx, dy);
        // The base view scrolls its backing store. Repaint the fixed bands
        // and the area from which the old fixed pixels were copied.
        if (fixedRows() || fixedCols())
            viewport()->update();
    }
    void paintEvent(QPaintEvent *event) override {
        QTableWidget::paintEvent(event);
        if ((!fixedRows() && !fixedCols()) || (!verticalOffset() && !horizontalOffset()))
            return;
        QPainter painter(viewport());
        auto opt = viewOptions();
        auto cell = [&](int row, int col, int x, int y) {
            opt.rect = QRect(x, y, columnWidth(col), rowHeight(row));
            if (!event->region().intersects(opt.rect))
                return;
            painter.fillRect(opt.rect, palette().button());
            delegate->paint(&painter, opt, model()->index(row, col));
        };
        int w = viewport()->width(), h = viewport()->height(), l = left(), t = top();
        for (int r = 0, y = 0; r < fixedRows() && y < h; y += rowHeight(r++)) {
            for (int c = 0, x = 0; c < fixedCols() && x < w; x += columnWidth(c++))
                cell(r, c, x, y);
            painter.save();
            painter.setClipRect(l, 0, qMax(0, w - l), t);
            for (int v = first(true); v < columnCount(); ++v) {
                int col = horizontalHeader()->logicalIndex(v), x = columnViewportPosition(col);
                if (x >= w)
                    break;
                cell(r, col, x, y);
            }
            painter.restore();
        }
        painter.setClipRect(0, t, l, qMax(0, h - t));
        for (int v = first(false); v < rowCount() && l > 0; ++v) {
            int row = verticalHeader()->logicalIndex(v), y = rowViewportPosition(row);
            if (y >= h)
                break;
            for (int c = 0, x = 0; c < fixedCols() && x < w; x += columnWidth(c++))
                cell(row, c, x, y);
        }
    }
    Drag hit(QPoint pos) const {
        // VCL uses its fixed cells as interactive headers. Detect the
        // section edge in the same coordinates used to paint those cells.
        for (bool x : {true, false}) {
            if (x ? pos.y() >= top() : pos.x() >= left())
                continue;
            auto bar = x ? horizontalHeader() : verticalHeader();
            int pixel = x ? pos.x() : pos.y(), n = x ? fixedCols() : fixedRows();
            int section = bar->logicalIndexAt(pixel), start = bar->sectionViewportPosition(section);
            if (pixel < frozen(bar, n)) {
                section = 0;
                start = 0;
                while (section < n && start + bar->sectionSize(section) <= pixel)
                    start += bar->sectionSize(section++);
            }
            if (section < 0)
                continue;
            int size = bar->sectionSize(section);
            if (yes(x ? "可调整列宽" : "可调整行高")) {
                if (start + size - pixel <= 4)
                    return {bar, section, pixel, size, true};
                int prior = bar->visualIndex(section) - 1;
                if (pixel - start < 4 && prior >= 0) {
                    auto previous = bar->logicalIndex(prior);
                    return {bar, previous, pixel, bar->sectionSize(previous), true};
                }
            }
            if (section >= n && yes(x ? "可调整列位置" : "可调整行位置"))
                return {bar, section, pixel, size, false};
        }
        return {};
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            drag = hit(event->pos());
            if (drag.axis || event->x() < left() || event->y() < top()) {
                event->accept();
                return;
            }
        }
        QTableWidget::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (drag.axis && event->buttons().testFlag(Qt::LeftButton)) {
            if (drag.resize) {
                int delta = (drag.axis == horizontalHeader() ? event->x() : event->y()) - drag.press;
                drag.axis->resizeSection(drag.section, qBound(1, drag.initial + delta, 8192));
            }
            event->accept();
            return;
        }
        auto hover = hit(event->pos());
        if (hover.axis)
            viewport()->setCursor(!hover.resize                      ? Qt::OpenHandCursor
                                  : hover.axis == horizontalHeader() ? Qt::SplitHCursor
                                                                     : Qt::SplitVCursor);
        else
            viewport()->unsetCursor();
        QTableWidget::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton && drag.axis) {
            auto current = drag;
            drag = {};
            bool x = current.axis == horizontalHeader();
            int from = current.axis->visualIndex(current.section);
            int to = current.axis->visualIndexAt(x ? event->x() : event->y());
            if (!current.resize && from >= 0 && to >= (x ? fixedCols() : fixedRows()) && to != from)
                current.axis->moveSection(from, to);
            event->accept();
            return;
        }
        QTableWidget::mouseReleaseEvent(event);
    }
    int visible(bool horizontal) const {
        auto bar = horizontal ? horizontalHeader() : verticalHeader();
        int end = bar->visualIndexAt((horizontal ? viewport()->width() : viewport()->height()) - 1);
        if (end < 0)
            end = bar->count() - 1;
        return qMax(0, end - first(horizontal) + 1);
    }
    QVariant get(const QString &key) const override {
        if (key == "行数")
            return rowCount();
        if (key == "列数")
            return columnCount();
        if (key == "当前行")
            return currentRow();
        if (key == "当前列")
            return currentColumn();
        if (key == "当前单元格可否编辑")
            return editable(currentRow(), currentColumn());
        if (key == "固定行数")
            return fixedRows();
        if (key == "固定列数")
            return fixedCols();
        if (key == "表格高度")
            return verticalHeader()->length();
        if (key == "表格宽度")
            return horizontalHeader()->length();
        if (key == "首可见列")
            return first(true);
        if (key == "首可见行")
            return first(false);
        if (key == "可见列数")
            return visible(true);
        if (key == "可见行数")
            return visible(false);
        if (key == "键值项目")
            return pairs();
        if (key == "键值标题" && header())
            return content(0, 0) + "\r\n" + content(0, 1) + "\r\n";
        return VclState::get(key);
    }
    void changed(const QString &key) override;
    void keyPressEvent(QKeyEvent *event) override {
        if (keys && event->key() == Qt::Key_Insert && yes("可添加键")) {
            insertKey({}, {}, false);
            return;
        }
        if (keys && event->key() == Qt::Key_Delete && event->modifiers() & Qt::ControlModifier &&
            yes("可删除键")) {
            removeKey(currentRow());
            return;
        }
        QTableWidget::keyPressEvent(event);
    }

public:
    Grid(int id, const QJsonObject &settings, QWidget *parent);
    std::optional<QVariant> command(int op, const QVariantList &args) override;
};

void Grid::changed(const QString &key) {
    if (key == "当前行" || key == "当前列") {
        int row = key == "当前行" ? num(key) : currentRow(),
            col = key == "当前列" ? num(key) : currentColumn();
        if (valid(row, col))
            setCurrentCell(row, col);
        return;
    }
    if (key == "首可见行" || key == "首可见列") {
        auto bar = key == "首可见行" ? verticalScrollBar() : horizontalScrollBar();
        int lower = key == "首可见行" ? fixedRows() : fixedCols();
        bar->setValue(qMax(lower, num(key)) - lower);
        return;
    }
    if (key == "键值项目") {
        resetPairs(strVal(key));
        return;
    }
    if (key == "键值标题") {
        titles();
        return;
    }
    if (key == "显示标题栏") {
        bool previous = property("_hasHeader").toBool();
        if (previous != bool(header())) {
            if (previous)
                removeRow(0);
            else {
                insertRow(0);
                titles();
            }
            setProperty("_hasHeader", header());
        }
    }
    if (key.isEmpty() || key == "行数" || key == "列数") {
        auto columns = keys ? 2 : key == "行数" ? columnCount() : qBound(1, num("列数"), 4096);
        auto rows = key == "列数" ? rowCount() : qBound(1 + header(), num("行数"), 65536);
        if (qint64(rows) * columns > 524288) {
            if (!key.isEmpty())
                return;
            rows = 524288 / columns;
        }
        {
            QSignalBlocker block(this);
            if (rows < rowCount())
                setRowCount(rows);
            setColumnCount(columns);
            setRowCount(rows);
            if (key.isEmpty() && keys) {
                setProperty("_hasHeader", header());
                if (!strVal("键值项目").isEmpty())
                    resetPairs(strVal("键值项目"));
                else
                    titles();
            }
            int r = key.isEmpty() ? num("当前行") : currentRow();
            int c = key.isEmpty() ? num("当前列") : currentColumn();
            setCurrentCell(qBound(0, r, rowCount() - 1), qBound(0, c, columnCount() - 1));
        }
    }
    delegate->count = qBound(1, num("下拉列表最大高度"), 256);
    setFrameShape(num(keys ? "边框风格" : "有边框") ? QFrame::StyledPanel : QFrame::NoFrame);
    bool selectable = yes("区域选择");
    setSelectionMode(selectable ? ContiguousSelection : SingleSelection);
    setSelectionBehavior(yes("整行选择") ? SelectRows : SelectItems);
    setEditTriggers(!yes("允许编辑")        ? NoEditTriggers
                    : yes("总是显示编辑框") ? AllEditTriggers
                                            : EditTriggers(DoubleClicked | EditKeyPressed | AnyKeyPressed));
    setTabKeyNavigation(yes("Tab键移动焦点"));
    setHorizontalScrollBarPolicy(num("滚动条") & 1 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(num("滚动条") & 2 ? Qt::ScrollBarAsNeeded : Qt::ScrollBarAlwaysOff);
    horizontalScrollBar()->setTracking(yes("滚动条跟踪"));
    verticalScrollBar()->setTracking(yes("滚动条跟踪"));
    verticalHeader()->setSectionsMovable(yes("可调整行位置"));
    horizontalHeader()->setSectionsMovable(yes("可调整列位置"));
    horizontalHeader()->setSectionResizeMode(yes("可调整列宽") ? QHeaderView::Interactive
                                                               : QHeaderView::Fixed);
    verticalHeader()->setSectionResizeMode(yes("可调整行高") ? QHeaderView::Interactive
                                                             : QHeaderView::Fixed);
    horizontalHeader()->setDefaultSectionSize(qBound(1, num("默认列宽度"), 8192));
    verticalHeader()->setDefaultSectionSize(qBound(1, num("默认行高度"), 8192));
    if (keys) {
        horizontalHeader()->setStretchLastSection(true);
        if (yes("自动调整键列尺寸"))
            horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
        auto p = palette();
        p.setColor(QPalette::Base, color(num("底色"), QPalette::Base));
        setPalette(p);
        setFont(logFont(blob("字体"), font()));
    }
    viewport()->update();
}
Grid::Grid(int id, const QJsonObject &settings, QWidget *parent)
    : QTableWidget(parent), VclState(id, settings), keys(id == 12) {
    horizontalHeader()->hide();
    verticalHeader()->hide();
    setMouseTracking(true);
    horizontalHeader()->setMinimumSectionSize(1);
    verticalHeader()->setMinimumSectionSize(1);
    setShowGrid(false);
    setItemDelegate(delegate);
    delegate->editable = [this](const QModelIndex &idx) {
        return editable(idx.row(), idx.column());
    };
    delegate->notify = [this](const QString &event, QVariantList) {
        if (keys)
            fire(event);
    };
    delegate->text = [this](const QString &event, const QModelIndex &idx, const QString &value) {
        return requested(event, idx.row(), idx.column(), value);
    };
    delegate->accept = [this](const QModelIndex &idx, const QString &text) {
        if (!keys)
            return true;
        auto r = idx.row(), c = idx.column();
        if (!c && !differentKey(r, text))
            return false;
        fire("数据被确认", {r, c, c ? content(r, 0) : text, c ? text : content(r, 1)});
        return true;
    };
    delegate->decorate = [this](QStyleOptionViewItem &style, const QModelIndex &idx) {
        int r = idx.row(), c = idx.column();
        if (r < fixedRows() || c < fixedCols()) {
            style.backgroundBrush = color(num(keys ? "标题栏颜色" : "固定行列颜色"), QPalette::Button);
            style.state &= ~QStyle::State_Selected;
        } else if (!yes("高亮选中") && !hasFocus())
            style.state &= ~QStyle::State_Selected;
        if (!keys || querying)
            return;
        style.text = requested("取文本", r, c, style.text);
        if (!bound("刷新表格"))
            return;
        QScopedValueRollback<bool> guard(querying, true);
        const auto &rect = style.rect;
        int state = ((style.state & QStyle::State_Selected) ? 1 : 0) |
                    ((style.state & QStyle::State_HasFocus) ? 2 : 0) |
                    ((r < fixedRows() || c < fixedCols()) ? 4 : 0);
        fire("刷新表格", {r, c, rect.left(), rect.top(), rect.right(), rect.bottom(), state});
    };
    delegate->lines = [this](QPainter *p, const QRect &area, const QModelIndex &idx) {
        gridLines(p, area, idx);
    };
    changed({});
    connect(this, &QTableWidget::currentCellChanged, this,
            [this](int row, int col, int lastRow, int lastCol) {
                if (!valid(row, col))
                    return;
                if (fire(keys ? "选中表格被改变" : "单元格被选择", {row, col}) == 0 &&
                    valid(lastRow, lastCol)) {
                    QSignalBlocker block(this);
                    setCurrentCell(lastRow, lastCol);
                }
            });
    if (keys) {
        connect(this, &QTableWidget::cellChanged, this, [this](int row, int col) {
            fire("置文本", {row, col, content(row, col)});
            fire("文本被改变");
        });
        connect(this, &QTableWidget::cellClicked, this, [this] { fire("表格被单击"); });
        connect(this, &QTableWidget::cellDoubleClicked, this, [this] { fire("表格被双击"); });
        for (auto bar : {horizontalScrollBar(), verticalScrollBar()})
            connect(bar, &QScrollBar::valueChanged, this, [this] { fire("首可见行或首可见列被改变"); });
    } else {
        connect(horizontalHeader(), &QHeaderView::sectionMoved, this,
                [this](int, int from, int to) { fire("列被移动", {from, to}); });
        connect(verticalHeader(), &QHeaderView::sectionMoved, this,
                [this](int, int from, int to) { fire("行被移动", {from, to}); });
    }
}
std::optional<QVariant> Grid::command(int op, const QVariantList &args) {
    auto a = number(args, 0), b = number(args, 1);
    if (!keys) {
        switch (op) {
            case 1:
                return content(a, b);
            case 2:
                return setTextAt(a, b, args.value(2).toString());
            case 3:
                return dataAt(a, b, Payload).toInt();
            case 4:
                return setDataAt(a, b, args.value(2).toInt(), Payload);
            default:
                return std::nullopt;
        }
    }
    const auto name = args.value(0).toString(), value = args.value(1).toString();
    const bool row = a >= header() && a < rowCount();
    switch (op) {
        case 12:
            return setTextAt(a, b, args.value(2).toString());
        case 13:
            return valid(a, b) ? requested("取文本", a, b, content(a, b)) : QString{};
        case 14:
            return row && b >= 0 && b <= 2 && setDataAt(a, 1, b, EditKind);
        case 15:
            return dataAt(a, 1, EditKind).toInt();
        case 16:
            return row && setDataAt(a, 1, value, Choices);
        case 17:
            return dataAt(a, 1, Choices).toString();
        case 18:
            return row && setDataAt(a, 1, bool(b), ReadOnly);
        case 19:
            return dataAt(a, 1, ReadOnly).toBool();
        case 20:
            return row && setDataAt(a, 1, value, Mask);
        case 21:
            return row ? requested("取掩码", a, 1, dataAt(a, 1, Mask).toString()) : QString{};
        case 22:
            return row && setTextAt(a, 0, value);
        case 23:
            return row ? content(a, 0) : QString{};
        case 24:
            return row && b >= 0 && setDataAt(a, 1, b, Limit);
        case 25:
            return dataAt(a, 1, Limit).toInt();
        case 26: {
            auto found = findKey(name);
            if (found < 0)
                return insertKey(name, value, true) >= 0;
            return setTextAt(found, 1, value);
        }
        case 27:
            return content(findKey(name), 1);
        case 28: {
            auto right = number(args, 2), bottom = number(args, 3);
            if (!valid(b, a) || !valid(bottom, right) || a > right || b > bottom)
                return false;
            setCurrentCell(b, a);
            selectionModel()->select(QItemSelection(model()->index(b, a), model()->index(bottom, right)),
                                     QItemSelectionModel::ClearAndSelect);
            return true;
        }
        case 29: {
            auto ranges = selectedRanges();
            if (ranges.isEmpty())
                return QVariant(QVariantList{false, 0, 0, 0, 0});
            auto r = ranges.first();
            return QVariant(QVariantList{true, r.leftColumn(), r.topRow(), r.rightColumn(), r.bottomRow()});
        }
        case 30:
            return row &&
                   (dataAt(a, 1, EditKind).toInt() == 2 || !dataAt(a, 1, Choices).toString().isEmpty());
        case 31:
            return removeKey(a);
        case 32:
            return findKey(name);
        case 33:
            return insertKey(name, value, args.value(2).toBool());
        default:
            return std::nullopt;
    }
}

int edge(QWidget *widget) {
    auto state = dynamic_cast<VclState *>(widget);
    return state ? state->read("对齐").value_or(QString{}).toInt() : 0;
}
void alignChildren(QWidget *parent) {
    if (!parent || parent->property("_vcl_aligning").toBool())
        return;
    struct Dock {
        QPointer<QWidget> control;
        int edge, position;
    };
    QVector<Dock> items;
    for (auto child : parent->findChildren<QWidget *>(QString{}, Qt::FindDirectChildrenOnly)) {
        if (child->isHidden())
            continue;
        auto side = edge(child);
        if (side <= 0 || side > 5)
            continue;
        auto pos = side <= 2 ? child->y() : child->x();
        items.append({child, side, side == 2 || side == 4 ? -pos : pos});
    }
    if (items.isEmpty())
        return;
    std::stable_sort(items.begin(), items.end(), [](const Dock &a, const Dock &b) {
        return a.edge == b.edge ? a.position < b.position : a.edge < b.edge;
    });
    parent->setProperty("_vcl_aligning", true);
    auto area = parent->contentsRect();
    for (const auto &item : items) {
        auto w = item.control;
        if (!w)
            continue;
        int width = qBound(0, w->width(), qMax(0, area.width()));
        int height = qBound(0, w->height(), qMax(0, area.height()));
        auto bounds = area;
        switch (item.edge) {
            case 1:
                bounds.setHeight(height);
                area.setTop(area.top() + height);
                break;
            case 2:
                bounds.setTop(area.bottom() + 1 - height);
                area.setBottom(area.bottom() - height);
                break;
            case 3:
                bounds.setWidth(width);
                area.setLeft(area.left() + width);
                break;
            case 4:
                bounds.setLeft(area.right() + 1 - width);
                area.setRight(area.right() - width);
                break;
        }
        w->setGeometry(bounds);
    }
    parent->setProperty("_vcl_aligning", QVariant{});
}
class Docked : public QWidget, public VclState {
    QPointer<QWidget> host;
    void watch() {
        if (host == parentWidget())
            return;
        if (host)
            host->removeEventFilter(this);
        host = parentWidget();
        if (host)
            host->installEventFilter(this);
    }
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (host == obj && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
            alignChildren(host);
        return QWidget::eventFilter(obj, event);
    }
    void changeEvent(QEvent *event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::ParentChange)
            watch();
    }
    void showEvent(QShowEvent *) override {
        watch();
        alignChildren(host);
    }
    void hideEvent(QHideEvent *) override {
        if (host && host->isVisible())
            alignChildren(host);
    }

protected:
    Docked(int id, const QJsonObject &settings, QWidget *parent) : QWidget(parent), VclState(id, settings) {
        watch();
    }
};
class Panel final : public Docked {
    QImage background;
    void changed(const QString &key) override {
        if (key.isEmpty() || key == "底图")
            background = decodeImage(blob("底图"));
        if (key.isEmpty() || key == "边框") {
            int frame = num("边框") ? 2 : 0;
            setContentsMargins(frame, frame, frame, frame);
        }
        if (key == "对齐")
            alignChildren(parentWidget());
        update();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.fillRect(rect(), color(num("底色"), QPalette::Window));
        if (!background.isNull())
            blitImage(painter, contentsRect(), background, num("底图方式"));
        if (auto frame = num("边框")) {
            QStyleOptionFrame option;
            option.initFrom(this);
            option.lineWidth = 1;
            option.midLineWidth = 0;
            option.state |= frame == 2 ? QStyle::State_Raised : QStyle::State_Sunken;
            style()->drawPrimitive(QStyle::PE_Frame, &option, &painter, this);
        }
    }

public:
    Panel(int id, const QJsonObject &settings, QWidget *parent) : Docked(id, settings, parent) {
        changed({});
    }
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        if (type == 3 && op == 0) {
            setToolTip(args.value(0).toString());
            return QVariant{};
        }
        return std::nullopt;
    }
};
class Divider final : public Docked {
    QPointer<QWidget> neighbor;
    QPointer<QRubberBand> guide;
    QPoint origin;
    int start = 0, pending = 0;
    bool hot = false;
    QVariantAnimation fade;
    bool horizontal() const { return num("对齐") <= 2; }
    int sign() const { return num("对齐") == 2 || num("对齐") == 4 ? -1 : 1; }
    void changed(const QString &key) override {
        if (key.isEmpty() || key == "对齐") {
            setCursor(horizontal() ? Qt::SplitVCursor : Qt::SplitHCursor);
            if (!key.isEmpty())
                alignChildren(parentWidget());
        }
        update();
    }
    void hover(bool on) {
        hot = on;
        if (type == 17) {
            auto old = fade.currentValue().toReal();
            fade.stop();
            fade.setStartValue(old);
            fade.setEndValue(hot ? 1. : 0.);
            fade.setDuration(16 * qBound(1, num("渐变速度"), 32));
            fade.start();
        }
        update();
    }
    void enterEvent(QEvent *) override { hover(true); }
    void leaveEvent(QEvent *) override { hover(false); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        if (type == 17) {
            auto blend = [this](const QString &normal, const QString &active) {
                auto a = color(num(normal), QPalette::Button), b = color(num(active), QPalette::Highlight);
                auto weight = fade.currentValue().toReal();
                auto mix = [weight](int x, int y) {
                    return qRound(x * (1 - weight) + y * weight);
                };
                return QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
            };
            QLinearGradient gradient(0, 0, horizontal() ? 0 : width(), horizontal() ? height() : 0);
            gradient.setColorAt(0, blend("默认渐变起始颜色", "高亮渐变起始颜色"));
            gradient.setColorAt(1, blend("默认渐结束始颜色", "高亮渐变结束颜色"));
            p.fillRect(rect(), gradient);
        } else {
            p.fillRect(rect(), color(num("底色"), QPalette::Button));
            if (yes("斜边")) {
                p.setPen(palette().color(QPalette::Light));
                p.drawLine(rect().topLeft(), horizontal() ? rect().topRight() : rect().bottomLeft());
                p.setPen(palette().color(QPalette::Dark));
                p.drawLine(rect().bottomRight(), horizontal() ? rect().bottomLeft() : rect().topRight());
            }
        }
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton || !parentWidget())
            return;
        int distance = INT_MAX;
        neighbor = nullptr;
        for (auto sibling :
             parentWidget()->findChildren<QWidget *>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (sibling == this || sibling->isHidden() || edge(sibling) != num("对齐"))
                continue;
            auto p = horizontal() ? y() : x(), q = horizontal() ? sibling->y() : sibling->x();
            int difference = sign() * (p - q);
            if (difference < 0 || difference >= distance)
                continue;
            distance = difference;
            neighbor = sibling;
        }
        if (!neighbor)
            return;
        origin = event->globalPos();
        pending = start = horizontal() ? neighbor->height() : neighbor->width();
        if (num("移动时显示方式") == 1 || num("移动时显示方式") == 2) {
            guide = new QRubberBand(QRubberBand::Rectangle, parentWidget());
            guide->setGeometry(geometry());
            guide->show();
        }
    }
    void applySize() {
        if (!neighbor)
            return;
        if (horizontal())
            neighbor->resize(neighbor->width(), pending);
        else
            neighbor->resize(pending, neighbor->height());
        alignChildren(parentWidget());
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (!neighbor || !parentWidget() || !(event->buttons() & Qt::LeftButton))
            return;
        const auto delta = event->globalPos() - origin;
        int limit =
            qMax(0, horizontal() ? parentWidget()->height() - height() : parentWidget()->width() - width());
        int min = qBound(0, num("最小尺寸"), limit);
        int value = start + sign() * (horizontal() ? delta.y() : delta.x());
        value = value < min && yes("自动吸附") ? 0 : qBound(min, value, limit);
        QVariantList args{value};
        if (notify("正在改变大小", args) == 0 || !neighbor)
            return;
        pending = qBound(0, args.value(0).toInt(), limit);
        if (num("移动时显示方式") == 3)
            applySize();
        else if (guide) {
            int offset = sign() * (pending - start);
            guide->setGeometry(geometry().translated(horizontal() ? 0 : offset, horizontal() ? offset : 0));
        }
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() != Qt::LeftButton)
            return;
        if (guide)
            delete guide;
        if (!neighbor)
            return;
        applySize();
        neighbor = nullptr;
        if (pending != start)
            fire("被移动");
    }

public:
    Divider(int id, const QJsonObject &settings, QWidget *parent) : Docked(id, settings, parent) {
        connect(&fade, &QVariantAnimation::valueChanged, this, [this] { update(); });
        changed({});
    }
    ~Divider() override {
        if (guide)
            delete guide;
    }
};

class Scroll final : public QWidget, public VclState {
    QScrollBar *horizontal = nullptr, *vertical = nullptr;
    QPoint offset;
    bool reposition = false, queued = false;
    QList<QWidget *> contents() const {
        auto items = findChildren<QWidget *>(QString{}, Qt::FindDirectChildrenOnly);
        items.removeAll(horizontal);
        items.removeAll(vertical);
        return items;
    }
    void scrolled() {
        if (reposition)
            return;
        QScopedValueRollback<bool> guard(reposition, true);
        QPoint target(horizontal->value(), vertical->value());
        for (auto item : contents())
            item->move(item->pos() + offset - target);
        offset = target;
    }
    void layoutContents() {
        if (!horizontal || !vertical || reposition)
            return;
        auto area = contentsRect();
        int w = qBound(0, num("横向滚动条尺寸"), 1 << 24), h = qBound(0, num("纵向滚动条尺寸"), 1 << 24);
        for (auto item : contents()) {
            item->installEventFilter(this);
            if (!yes("自动调整滚动条") || item->isHidden())
                continue;
            w = qMax(w, item->geometry().right() + offset.x() + 1);
            h = qMax(h, item->geometry().bottom() + offset.y() + 1);
        }
        int bar = style()->pixelMetric(QStyle::PM_ScrollBarExtent);
        bool showH = false, showV = false;
        for (int i = 0; i < 2; ++i) {
            showH = yes("显示横向滚动条") && w > area.width() - (showV ? bar : 0);
            showV = yes("显示纵向滚动条") && h > area.height() - (showH ? bar : 0);
        }
        int width = qMax(0, area.width() - (showV ? bar : 0)),
            height = qMax(0, area.height() - (showH ? bar : 0));
        horizontal->setGeometry(area.left(), area.top() + height, width, bar);
        vertical->setGeometry(area.left() + width, area.top(), bar, height);
        horizontal->setVisible(showH);
        vertical->setVisible(showV);
        horizontal->setPageStep(width);
        vertical->setPageStep(height);
        horizontal->setRange(0, qMax(0, w - width));
        vertical->setRange(0, qMax(0, h - height));
        horizontal->raise();
        vertical->raise();
        if (yes("自动调整尺寸"))
            updateGeometry();
    }
    void scheduleLayout() {
        if (queued || reposition)
            return;
        queued = true;
        QTimer::singleShot(0, this, [this] {
            queued = false;
            layoutContents();
        });
    }
    void childEvent(QChildEvent *event) override {
        if (event->added() || event->removed())
            scheduleLayout();
    }
    bool eventFilter(QObject *obj, QEvent *event) override {
        if (event->type() == QEvent::Move || event->type() == QEvent::Resize ||
            event->type() == QEvent::Show || event->type() == QEvent::Hide)
            scheduleLayout();
        return QWidget::eventFilter(obj, event);
    }
    void wheelEvent(QWheelEvent *event) override {
        auto bar = event->modifiers().testFlag(Qt::ShiftModifier) || !vertical->isVisible() ? horizontal
                                                                                            : vertical;
        if (!bar->isVisible()) {
            event->ignore();
            return;
        }
        int delta = event->angleDelta().y() ? event->angleDelta().y() : event->angleDelta().x();
        bar->setValue(bar->value() - delta / 3);
        event->accept();
    }
    void resizeEvent(QResizeEvent *) override { layoutContents(); }
    void showEvent(QShowEvent *) override { layoutContents(); }
    QVariant get(const QString &key) const override {
        if (key == "横向滚动条位置")
            return horizontal->value();
        if (key == "纵向滚动条位置")
            return vertical->value();
        return VclState::get(key);
    }
    void changed(const QString &key) override {
        auto p = palette();
        p.setColor(QPalette::Window, color(num("底色"), QPalette::Window));
        setPalette(p);
        int frame = num("边框") ? 1 : 0;
        setContentsMargins(frame, frame, frame, frame);
        layoutContents();
        if (key.isEmpty() || key == "横向滚动条位置")
            horizontal->setValue(num("横向滚动条位置"));
        if (key.isEmpty() || key == "纵向滚动条位置")
            vertical->setValue(num("纵向滚动条位置"));
    }

public:
    Scroll(const QJsonObject &settings, QWidget *parent) : QWidget(parent), VclState(16, settings) {
        setAutoFillBackground(true);
        horizontal = new QScrollBar(Qt::Horizontal, this);
        vertical = new QScrollBar(Qt::Vertical, this);
        for (auto bar : {horizontal, vertical})
            connect(bar, &QScrollBar::valueChanged, this, [this] { scrolled(); });
        changed({});
    }
};
} // namespace

QWidget *makeVclBase(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    if (kind.isEmpty())
        return nullptr;
    const auto &specs = vcl::definitions();
    for (int id = 1; id < specs.size(); ++id) {
        if (kind != specs.at(id).name)
            continue;
        switch (id) {
            case 2:
            case 3:
                return new Panel(id, settings, parent);
            case 4:
            case 12:
                return new Grid(id, settings, parent);
            case 5:
                return new Combo(settings, parent);
            case 6:
            case 7:
            case 15:
            case 19:
                return new Dialog(id, settings, parent);
            case 8:
            case 9:
                return new Editor(id, settings, parent);
            case 10:
            case 20:
                return new PictureButton(id, settings, parent);
            case 11:
                return new Radios(settings, parent);
            case 14:
                return new Hotkey(settings, parent);
            case 16:
                return new Scroll(settings, parent);
            case 17:
            case 18:
                return new Divider(id, settings, parent);
        }
    }
    return nullptr;
}
bool bindVclBase(QObject *object, const QString &event, EventHandler handler) {
    auto state = dynamic_cast<VclState *>(object);
    return state && state->bind(event, std::move(handler));
}
std::optional<QString> readVclBase(QObject *object, const QString &key) {
    if (auto state = dynamic_cast<VclState *>(object))
        return state->read(key);
    return std::nullopt;
}
bool writeVclBase(QObject *object, const QString &key, const QString &value) {
    auto state = dynamic_cast<VclState *>(object);
    return state && state->write(key, value);
}
std::optional<QByteArray> vclbaseBytes(QObject *object, const QString &key) {
    if (auto state = dynamic_cast<VclState *>(object))
        return state->readBytes(key);
    return std::nullopt;
}
bool writeVclBaseBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto state = dynamic_cast<VclState *>(object);
    return state && state->writeBytes(key, value);
}
std::optional<QVariant> vclbaseCommand(QObject *object, int op, const QVariantList &args) {
    if (auto state = dynamic_cast<VclState *>(object))
        return state->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
