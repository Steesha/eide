#include "jedi.hpp"
#include "drawing.hpp"
#include "../rt.hpp"
#include <QtEndian>

namespace e::rt {
namespace {
constexpr int tipLimit = 8 * 1024 * 1024;
QStringList splitLines(QString text) {
    text.replace("\r\n", "\n").replace('\r', '\n');
    if (text.endsWith('\n'))
        text.chop(1);
    return text.isEmpty() ? QStringList{} : text.split('\n');
}
QColor controlColor(int value, QPalette::ColorRole fallback) {
    if (value >= 0)
        return rgbOf(value);
    auto palette = QApplication::palette();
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
        case 16:
            return palette.color(QPalette::Disabled, QPalette::Text);
        default:
            return palette.color(fallback);
    }
}
QVariantMap legacy(int type, const QJsonObject &settings) {
    auto raw = QByteArray::fromBase64(settings["原属性"].toString().toLatin1());
    auto word = [&](int offset) {
        return int(qFromLittleEndian<qint32>(raw.constData() + offset));
    };
    if (type == 4)
        return {{"提示标题", "你知道吗？"},
                {"窗口标题", "每日一贴"},
                {"提示框标题", "在启动时显示"},
                {"关闭按钮标题", "关闭 (C)"},
                {"下一帖按钮标题", "下一帖 (&N)"}};
    if (raw.size() < 4 || word(0) != 1)
        return {};
    if (type == 1 && raw.size() >= 20)
        return {{"接收组合手势", word(4)}, {"检测单位", word(8)}, {"底色", word(12)}, {"边框", word(16)}};
    if (type == 5 && raw.size() >= 112) {
        auto length = word(96);
        if (length < 0 || length > raw.size() - 112)
            return {};
        return {{"背景颜色", word(4)},
                {"字体颜色", word(8)},
                {"字体", raw.mid(12, 60)},
                {"字体预览", word(72)},
                {"只列出Ansi字体", word(76)},
                {"只列出全真字体", word(80)},
                {"只列出定宽字体", word(84)},
                {"只列出非OEM字体", word(88)},
                {"只列出OEM字体", word(92)},
                {"被选字体名称", decode(raw.mid(100, length))},
                {"被选字体索引", word(100 + length)},
                {"高亮背景颜色", word(104 + length)},
                {"高亮字体颜色", word(108 + length)}};
    }
    return {};
}
class JediState : public VclProperties {
protected:
    JediState(int id, const QJsonObject &settings)
        : VclProperties(id, vcl::jediDefinitions().at(id), settings, legacy(id, settings)) {}
};

class Gesture final : public QFrame, public JediState {
    QPoint previous;
    QString sequence;
    bool tracking = false;
    void begin(QPoint point) {
        sequence.clear();
        previous = point;
        tracking = true;
    }
    void track(QPoint point) {
        if (!tracking || sequence.size() >= 8192)
            return;
        qint64 x = qint64(point.x()) - previous.x(), y = qint64(point.y()) - previous.y();
        if (qMax(qAbs(x), qAbs(y)) < num("检测单位") || (!x && !y))
            return;
        previous = point;
        // Eight 45-degree sectors. Diagonals are numbered like the keys
        // on the numeric keypad, matching the original sample's event text.
        constexpr double tangent = 0.414213562373095;
        QChar direction;
        if (qAbs(y) <= qAbs(x) * tangent)
            direction = x < 0 ? 'L' : 'R';
        else if (qAbs(x) <= qAbs(y) * tangent)
            direction = y < 0 ? 'U' : 'D';
        else
            direction = y < 0 ? (x < 0 ? '7' : '9') : (x < 0 ? '1' : '3');
        if (!sequence.endsWith(direction))
            sequence.append(direction);
    }
    void finish() {
        if (!tracking)
            return;
        tracking = false;
        if (sequence.isEmpty())
            return;
        if (yes("接收组合手势")) {
            fire("组合手势", {sequence});
            return;
        }
        if (sequence.size() != 1)
            return;
        const auto &events = vcl::jediDefinitions().at(1).events;
        int slot = QString("UDLR7193").indexOf(sequence.front());
        if (slot >= 0)
            fire(events.at(slot + 1));
    }
    void mousePressEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton)
            begin(event->pos());
        QFrame::mousePressEvent(event);
    }
    void mouseMoveEvent(QMouseEvent *event) override {
        if (event->buttons() & Qt::LeftButton)
            track(event->pos());
        QFrame::mouseMoveEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent *event) override {
        if (event->button() == Qt::LeftButton) {
            track(event->pos());
            finish();
        }
        QFrame::mouseReleaseEvent(event);
    }
    QVariant get(const QString &name) const override {
        if (name == "正在检测")
            return tracking;
        return JediState::get(name);
    }
    void changed(const QString &) override {
        props["检测单位"] = qMax(1, num("检测单位"));
        auto p = palette();
        p.setColor(QPalette::Window, controlColor(num("底色"), QPalette::Window));
        setPalette(p);
        setFrameShape(num("边框") ? QFrame::StyledPanel : QFrame::NoFrame);
        setFrameShadow(num("边框") == 2 ? QFrame::Raised : QFrame::Sunken);
    }

public:
    Gesture(const QJsonObject &settings, QWidget *parent) : QFrame(parent), JediState(1, settings) {
        setAutoFillBackground(true);
        changed({});
    }
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        QPoint point(args.value(0).toInt(), args.value(1).toInt());
        switch (op) {
            case 0:
                begin(point);
                break;
            case 1:
                finish();
                break;
            case 2:
                track(point);
                break;
            default:
                return std::nullopt;
        }
        return QVariant{};
    }
};

class FontChooser final : public QComboBox, public JediState {
    void select(const QString &name, int index) {
        QSignalBlocker block(this);
        auto before = currentText();
        if (!name.isEmpty())
            index = findText(name, Qt::MatchFixedString);
        if (index < 0 || index >= count()) {
            setCurrentIndex(-1);
            setEditText(name);
        } else
            setCurrentIndex(index);
        block.unblock();
        if (before != currentText())
            fire("字体被选择");
    }
    void refresh(bool initial) {
        auto name = initial ? strVal("被选字体名称") : currentText();
        QSignalBlocker block(this);
        clear();
        QFontDatabase fonts;
        auto families = fonts.families(yes("只列出Ansi字体") ? QFontDatabase::Latin : QFontDatabase::Any);
        for (const auto &family : families) {
            if (family.startsWith('@') || fonts.isPrivateFamily(family))
                continue;
            if (yes("只列出定宽字体") && !fonts.isFixedPitch(family))
                continue;
            if (yes("只列出全真字体") || yes("只列出OEM字体") || yes("只列出非OEM字体")) {
                auto raw = QRawFont::fromFont(QFont(family));
                if (yes("只列出全真字体") && raw.fontTable("loca").isEmpty())
                    continue;
                // The OpenType OS/2 table exposes the OEM code-page bit.
                // No platform-specific font handles cross the runtime ABI.
                auto table = raw.fontTable("OS/2");
                bool oem = table.size() >= 86 && qFromBigEndian<quint16>(table.constData()) >= 1 &&
                           (qFromBigEndian<quint32>(table.constData() + 78) & (1u << 30));
                if ((yes("只列出OEM字体") && !oem) || (yes("只列出非OEM字体") && oem))
                    continue;
            }
            addItem(family);
            if (yes("字体预览")) {
                auto sample = font();
                sample.setFamily(family);
                setItemData(count() - 1, sample, Qt::FontRole);
            }
        }
        int index = name.isEmpty() ? num("被选字体索引") : findText(name, Qt::MatchFixedString);
        if (index < 0 || index >= count()) {
            setCurrentIndex(-1);
            setEditText(name);
        } else
            setCurrentIndex(index);
    }
    QVariant get(const QString &key) const override {
        if (key == "被选字体名称")
            return currentText();
        if (key == "被选字体索引")
            return currentIndex();
        return JediState::get(key);
    }
    void changed(const QString &key) override {
        if (key == "被选字体名称") {
            select(strVal(key), -1);
            return;
        }
        if (key == "被选字体索引") {
            select({}, num(key));
            return;
        }
        auto p = palette();
        p.setColor(QPalette::Base, controlColor(num("背景颜色"), QPalette::Base));
        p.setColor(QPalette::Text, controlColor(num("字体颜色"), QPalette::Text));
        p.setColor(QPalette::Highlight, controlColor(num("高亮背景颜色"), QPalette::Highlight));
        p.setColor(QPalette::HighlightedText, controlColor(num("高亮字体颜色"), QPalette::HighlightedText));
        setPalette(p);
        view()->setPalette(p);
        setFont(logFont(blob("字体"), font()));
        if (key.isEmpty() || key == "字体" || key == "字体预览" || key.startsWith("只列出"))
            refresh(key.isEmpty());
    }

public:
    FontChooser(const QJsonObject &settings, QWidget *parent) : QComboBox(parent), JediState(5, settings) {
        setEditable(true);
        lineEdit()->setReadOnly(true);
        setInsertPolicy(NoInsert);
        setCompleter(nullptr);
        changed({});
        connect(this, qOverload<int>(&QComboBox::activated), this, [this] { fire("字体被选择"); });
    }
};

bool localPath(const QString &path) {
    auto value = QDir::fromNativeSeparators(path);
    return !value.isEmpty() && !value.contains(QChar::Null) && !value.startsWith("//") &&
           !value.startsWith("\\\\") && !value.contains("://");
}
class Tips final : public QWidget, public JediState {
    int index = 0;
    bool showing = false;
    void setVisible(bool) override { QWidget::setVisible(false); }
    bool load(QString name) {
        if (!localPath(name))
            return false;
        QFile input(name.replace('\\', '/'));
        if (!QFileInfo(input).isFile() || !input.open(QIODevice::ReadOnly) || input.size() > tipLimit)
            return false;
        auto bytes = input.read(tipLimit + 1);
        if (bytes.size() > tipLimit || input.error() != QFile::NoError)
            return false;
        auto utf8 = QString::fromUtf8(bytes);
        auto fallback = QTextCodec::codecForName(utf8.toUtf8() == bytes ? "UTF-8" : "GB18030");
        auto codec = QTextCodec::codecForUtfText(bytes, fallback);
        if (!codec)
            return false;
        auto content = codec->toUnicode(bytes);
        if (content.contains(QChar::Null))
            return false;
        props["提示内容"] = splitLines(content).join("\r\n");
        index = 0;
        return true;
    }
    bool save(QString name) const {
        if (!localPath(name))
            return false;
        auto content = strVal("提示内容");
        if (content.size() > tipLimit || content.contains(QChar::Null))
            return false;
        auto lines = splitLines(content);
        auto bytes = lines.isEmpty() ? QByteArray{} : ansi(lines.join("\r\n") + "\r\n");
        if (bytes.size() > tipLimit)
            return false;
        QSaveFile output(name.replace('\\', '/'));
        return output.open(QIODevice::WriteOnly) && output.write(bytes) == bytes.size() && output.commit();
    }
    void changed(const QString &key) override {
        if (key == "提示内容")
            index = 0;
    }
    bool openTips() {
        if (showing)
            return false;
        QScopedValueRollback<bool> guard(showing, true);
        fire("启动前");
        auto items = splitLines(strVal("提示内容"));
        QDialog dialog(window());
        dialog.setWindowTitle(strVal("窗口标题"));
        dialog.resize(456, 265);
        auto layout = new QVBoxLayout(&dialog);
        auto caption = new QLabel(strVal("提示标题"), &dialog);
        caption->setTextFormat(Qt::PlainText);
        auto headerFont = font();
        headerFont.setBold(true);
        caption->setFont(logFont(blob("提示标题字体"), headerFont));
        auto p = caption->palette();
        p.setColor(QPalette::WindowText, controlColor(num("提示标题颜色"), QPalette::WindowText));
        caption->setPalette(p);
        auto top = new QHBoxLayout;
        if (num("样式") != 1) {
            auto icon = new QLabel(&dialog);
            icon->setPixmap(style()->standardIcon(QStyle::SP_MessageBoxInformation).pixmap(26, 26));
            top->addWidget(icon);
        }
        top->addWidget(caption, 1);
        layout->addLayout(top);
        auto body = new QPlainTextEdit(&dialog);
        body->setReadOnly(true);
        body->setFont(logFont(blob("提示内容字体"), font()));
        p = body->palette();
        p.setColor(QPalette::Text, controlColor(num("提示内容颜色"), QPalette::Text));
        p.setColor(QPalette::Base, controlColor(num("底色"), QPalette::Base));
        body->setPalette(p);
        layout->addWidget(body, 1);
        auto bottom = new QHBoxLayout;
        auto onStart = new QCheckBox(strVal("提示框标题"), &dialog);
        onStart->setChecked(yes("在启动时显示"));
        onStart->setHidden(yes("隐藏提示框"));
        bottom->addWidget(onStart);
        bottom->addStretch();
        auto next = new QPushButton(strVal("下一帖按钮标题"), &dialog);
        auto close = new QPushButton(strVal("关闭按钮标题"), &dialog);
        next->setHidden(!yes("显示下一帖按钮"));
        next->setDisabled(yes("禁用下一帖按钮") || items.size() < 2);
        close->setHidden(!yes("显示关闭按钮"));
        close->setDisabled(yes("禁用关闭按钮"));
        close->setDefault(true);
        bottom->addWidget(next);
        bottom->addWidget(close);
        layout->addLayout(bottom);
        auto showNext = [&] {
            if (items.isEmpty())
                return;
            index %= items.size();
            body->setPlainText(items.at(index++));
        };
        showNext();
        connect(next, &QPushButton::clicked, &dialog, showNext);
        connect(close, &QPushButton::clicked, &dialog, &QDialog::accept);
        dialog.exec();
        props["在启动时显示"] = onStart->isChecked();
        fire("关闭后");
        return true;
    }

public:
    Tips(const QJsonObject &settings, QWidget *parent) : QWidget(parent), JediState(4, settings) {}
    std::optional<QVariant> command(int op, const QVariantList &args) override {
        switch (op) {
            case 5:
                return load(args.value(0).toString());
            case 6:
                return save(args.value(0).toString());
            case 7:
                return openTips();
            default:
                return std::nullopt;
        }
    }
};

QStringList filtersFor(QString source) {
    auto fields = source.split('|');
    QStringList filters;
    for (int i = 0; i + 1 < fields.size(); i += 2) {
        auto label = fields.at(i).section('(', 0, 0).trimmed();
        auto pattern = fields.at(i + 1).trimmed().replace(';', ' ');
        if (!pattern.isEmpty())
            filters << label + " (" + pattern + ")";
    }
    if (filters.isEmpty())
        filters << "所有文件 (*)";
    return filters;
}
class Input final : public QWidget, public JediState {
    QLineEdit *edit = new QLineEdit(this);
    QToolButton *button = new QToolButton(this);
    QStringListModel *choices = new QStringListModel(this);
    QCompleter *suggestions = new QCompleter(choices, this);
    bool prompting = false;
    QStringList dropped(const QMimeData *data) const {
        if (!yes("允许拖放") || yes("只读") || !data || !data->hasUrls())
            return {};
        QStringList valid;
        for (const auto &url : data->urls()) {
            if (!url.isLocalFile() || !url.host().isEmpty())
                continue;
            auto path = url.toLocalFile();
            if (!localPath(path))
                continue;
            QFileInfo f(path);
            if (type == 3 && !f.isDir())
                path = f.absolutePath();
            if (type == 2 && f.isDir())
                continue;
            valid << QDir::toNativeSeparators(path);
            if (!yes("允许多选") || valid.size() >= 1024)
                break;
        }
        return valid;
    }
    void dragEnterEvent(QDragEnterEvent *event) override {
        if (!dropped(event->mimeData()).isEmpty())
            event->acceptProposedAction();
    }
    void dropEvent(QDropEvent *event) override {
        auto paths = dropped(event->mimeData());
        if (paths.isEmpty())
            return;
        event->acceptProposedAction();
        applySelection(paths);
        fire("拖拽文件");
    }
    static QString unquoted(QString path) {
        if (path.size() >= 2 && path.startsWith('"') && path.endsWith('"'))
            return path.mid(1, path.size() - 2);
        return path;
    }
    void applySelection(QStringList paths) {
        for (auto &path : paths)
            path = QDir::toNativeSeparators(path);
        props["所有文件"] = paths.join("\r\n");
        if (yes("添加引号"))
            for (auto &path : paths)
                if (path.contains(' '))
                    path = '"' + path + '"';
        edit->setText(paths.value(0));
    }
    void prompt() {
        if (prompting)
            return;
        QScopedValueRollback<bool> guard(prompting, true);
        fire("按钮被单击");
        if (type == 6)
            return;
        fire("显示对话框前");
        bool directory = type == 3;
        bool saving = !directory && num("对话框类型") == 1;
        auto title = strVal(directory ? "提示文本" : "对话框标题");
        auto initial = strVal("初始目录");
        QFileDialog dialog(window(), title, localPath(initial) ? initial : QString{});
        dialog.setSupportedSchemes({"file"});
        dialog.setOption(QFileDialog::DontUseNativeDialog, yes("老式对话框"));
        dialog.setOption(QFileDialog::DontResolveSymlinks, yes("取快捷方式文件"));
        if (directory) {
            dialog.setFileMode(QFileDialog::Directory);
            dialog.setOption(QFileDialog::ShowDirsOnly, true);
            dialog.setOption(QFileDialog::ReadOnly, !yes("显示新建文件夹按钮"));
        } else {
            dialog.setAcceptMode(saving ? QFileDialog::AcceptSave : QFileDialog::AcceptOpen);
            dialog.setOption(QFileDialog::DontConfirmOverwrite, !yes("覆盖提示"));
            dialog.setOption(QFileDialog::ReadOnly, yes("只读方式打开"));
            dialog.setFileMode(!saving && yes("允许多选")         ? QFileDialog::ExistingFiles
                               : (!saving && yes("文件必须存在")) ? QFileDialog::ExistingFile
                                                                  : QFileDialog::AnyFile);
            auto filters = filtersFor(strVal("过滤器"));
            dialog.setNameFilters(filters);
            int chosen = qBound(1, num("过滤器索引"), filters.size());
            dialog.selectNameFilter(filters.at(chosen - 1));
            dialog.setDefaultSuffix(strVal("默认后缀"));
            if (yes("显示隐藏文件"))
                dialog.setFilter(dialog.filter() | QDir::Hidden);
        }
        auto existing = unquoted(edit->text());
        if (localPath(existing))
            dialog.selectFile(existing);
        if (dialog.exec() == QDialog::Accepted) {
            auto paths = dialog.selectedFiles();
            bool valid = !paths.isEmpty();
            for (const auto &path : paths) {
                if (!localPath(path)) {
                    valid = false;
                    break;
                }
                QFileInfo file(path);
                if ((yes("路径必须存在") && !file.absoluteDir().exists()) || (directory && !file.isDir()) ||
                    (yes("不可创建文件") && !file.exists())) {
                    valid = false;
                    break;
                }
                if (!file.exists() && yes("询问创建") &&
                    QMessageBox::question(window(), title, "文件尚不存在，是否使用此文件名？") !=
                        QMessageBox::Yes) {
                    valid = false;
                    break;
                }
            }
            if (valid) {
                if (!directory)
                    props["过滤器索引"] = dialog.nameFilters().indexOf(dialog.selectedNameFilter()) + 1;
                applySelection(paths);
            }
        }
        fire("显示对话框后");
    }
    void updateCompletion() {
        if (type == 6)
            choices->setStringList(splitLines(strVal("自动完成项")).mid(0, 65536));
        bool active = yes("自动提示") || yes("自动附加");
        suggestions->setCompletionMode(yes("自动提示") ? QCompleter::PopupCompletion
                                                       : QCompleter::InlineCompletion);
        suggestions->setCaseSensitivity(Qt::CaseInsensitive);
        bool filter = yes("自动过滤器前缀") || yes("自动过滤前缀");
        suggestions->setFilterMode(yes("自动添加搜索") && !filter ? Qt::MatchContains
                                                                  : Qt::MatchStartsWith);
        edit->setCompleter(active ? suggestions : nullptr);
    }
    void completeLocalPath(QString text) {
        if (type == 6 || !edit->completer())
            return;
        // Populate suggestions only after the user types a local path.
        // Never consult browser history, recent items, remote endpoints or
        // external search providers, including when old form flags are set.
        QStringList matches;
        text = QDir::fromNativeSeparators(text);
        if (localPath(text) && QDir::isAbsolutePath(text) && (yes("自动选择文件") || yes("自动选择目录"))) {
            int slash = text.lastIndexOf('/');
            auto directory = text.left(slash + 1);
            auto prefix = text.mid(slash + 1);
            QDir::Filters select = QDir::NoDotAndDotDot;
            if (yes("自动选择目录"))
                select |= QDir::Dirs;
            if (yes("自动选择文件"))
                select |= QDir::Files;
            QDirIterator it(directory, select);
            for (int n = 0; n < 4096 && it.hasNext() && matches.size() < 256; ++n) {
                auto path = it.next();
                if (!it.fileName().startsWith(prefix, Qt::CaseInsensitive))
                    continue;
                if (it.fileInfo().isDir())
                    path += '/';
                matches << QDir::toNativeSeparators(path);
            }
        }
        choices->setStringList(matches);
    }
    bool eventFilter(QObject *object, QEvent *event) override {
        if (object == edit && event->type() == QEvent::KeyPress) {
            auto e = static_cast<QKeyEvent *>(event);
            if (e->key() == Qt::Key_F4 && button->isEnabled()) {
                prompt();
                return true;
            }
            if ((e->key() == Qt::Key_Up || e->key() == Qt::Key_Down) && yes("方向键显示下拉框") &&
                edit->completer()) {
                suggestions->complete();
                return true;
            }
        }
        return QWidget::eventFilter(object, event);
    }
    QVariant get(const QString &key) const override {
        if (key == "内容" || key == "文件名")
            return edit->text();
        if (key == "长文件名" || key == "短文件名") {
            auto path = unquoted(edit->text());
            if (path.isEmpty())
                return QString{};
            if (key == "短文件名")
                return QFileInfo(path).fileName();
            return QDir::toNativeSeparators(QDir::cleanPath(path));
        }
        return JediState::get(key);
    }
    void icon() {
        if (blob("图片").isEmpty()) {
            button->setText("…");
            button->setIcon(type == 3 ? style()->standardIcon(QStyle::SP_DirOpenIcon) : QIcon{});
            return;
        }
        auto pix = QPixmap::fromImage(decodeImage(blob("图片")));
        auto parts = qBound(1, num("分割图片"), 4);
        QIcon icon;
        if (!pix.isNull() && pix.width() % parts == 0 && parts > 1) {
            int w = pix.width() / parts;
            icon.addPixmap(pix.copy(0, 0, w, pix.height()), QIcon::Normal);
            icon.addPixmap(pix.copy(w, 0, w, pix.height()), QIcon::Disabled);
            if (parts >= 3)
                icon.addPixmap(pix.copy(2 * w, 0, w, pix.height()), QIcon::Active);
            if (parts >= 4)
                icon.addPixmap(pix.copy(3 * w, 0, w, pix.height()), QIcon::Selected);
        } else
            icon = QIcon(pix);
        button->setIcon(icon);
    }
    void changed(const QString &key) override {
        if (key == "文件名" || key == "内容") {
            edit->setText(strVal(key));
            return;
        }
        if (key.isEmpty() || key == "掩码")
            edit->setInputMask(vclInputMask(strVal("掩码")));
        if (key.isEmpty())
            edit->setText(strVal("内容").isEmpty() ? strVal("文件名") : strVal("内容"));
        setAcceptDrops(yes("允许拖放"));
        if (key.isEmpty() || key == "图片" || key == "图片类型" || key == "分割图片")
            icon();
        edit->setReadOnly(yes("只读") || !yes("直接输入"));
        edit->setAlignment(num("文本位置") == 1   ? Qt::AlignRight
                           : num("文本位置") == 2 ? Qt::AlignHCenter
                                                  : Qt::AlignLeft);
        edit->setFrame(num("边框类型") != 0 || yes("单线边框"));
        edit->setFont(logFont(blob("字体"), font()));
        edit->setPlaceholderText(strVal("提示文本"));
        button->setVisible(yes("显示按钮"));
        button->setEnabled(!yes("只读") || yes("总是启用按钮"));
        button->setAutoRaise(yes("平面按钮"));
        button->setFixedWidth(qBound(1, num("按钮宽度"), 2048));
        auto p = edit->palette();
        p.setColor(QPalette::Base, controlColor(num("底色"), QPalette::Base));
        p.setColor(QPalette::Disabled, QPalette::Base,
                   controlColor(num("禁止状态背景颜色"), QPalette::Base));
        p.setColor(QPalette::Disabled, QPalette::Text,
                   controlColor(num("禁止状态文本颜色"), QPalette::Text));
        edit->setPalette(p);
        updateCompletion();
    }

public:
    Input(int id, const QJsonObject &settings, QWidget *parent) : QWidget(parent), JediState(id, settings) {
        auto layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        layout->addWidget(edit, 1);
        layout->addWidget(button);
        button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
        setFocusProxy(edit);
        edit->installEventFilter(this);
        edit->setAcceptDrops(false);
        changed({});
        connect(button, &QToolButton::clicked, this, [this] { prompt(); });
        connect(edit, &QLineEdit::textEdited, this,
                [this](const QString &text) { completeLocalPath(text); });
        connect(edit, &QLineEdit::textChanged, this, [this](const QString &text) {
            props["内容"] = text;
            if (type == 2) {
                props["文件名"] = text;
                if (!prompting)
                    props["所有文件"] = unquoted(text);
            }
            fire("内容被改变");
        });
    }
    std::optional<QVariant> command(int op, const QVariantList &) override {
        switch (op) {
            case 3:
                if (type != 2)
                    return std::nullopt;
                break;
            case 4:
                if (type != 3)
                    return std::nullopt;
                break;
            case 8:
                if (type != 6)
                    return std::nullopt;
                break;
            default:
                return std::nullopt;
        }
        if (button->isEnabled())
            prompt();
        return QVariant{};
    }
};
} // namespace

QWidget *makeJedi(const QString &kind, const QJsonObject &settings, QWidget *parent) {
    const auto &types = vcl::jediDefinitions();
    for (int id = 1; id < types.size(); ++id) {
        if (kind != types.at(id).name)
            continue;
        switch (id) {
            case 1:
                return new Gesture(settings, parent);
            case 2:
            case 3:
            case 6:
                return new Input(id, settings, parent);
            case 4:
                return new Tips(settings, parent);
            case 5:
                return new FontChooser(settings, parent);
        }
    }
    return nullptr;
}
bool bindJedi(QObject *object, const QString &event, EventHandler handler) {
    auto state = dynamic_cast<JediState *>(object);
    return state && state->bind(event, std::move(handler));
}
std::optional<QString> readJedi(QObject *object, const QString &key) {
    if (auto state = dynamic_cast<JediState *>(object))
        return state->read(key);
    return std::nullopt;
}
bool writeJedi(QObject *object, const QString &key, const QString &value) {
    auto state = dynamic_cast<JediState *>(object);
    return state && state->write(key, value);
}
std::optional<QByteArray> jediBytes(QObject *object, const QString &key) {
    if (auto state = dynamic_cast<JediState *>(object))
        return state->readBytes(key);
    return std::nullopt;
}
bool writeJediBytes(QObject *object, const QString &key, const QByteArray &value) {
    auto state = dynamic_cast<JediState *>(object);
    return state && state->writeBytes(key, value);
}
std::optional<QVariant> jediCommand(QObject *object, int op, const QVariantList &args) {
    if (auto state = dynamic_cast<JediState *>(object))
        return state->command(op, args);
    return std::nullopt;
}
} // namespace e::rt
