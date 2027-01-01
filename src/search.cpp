#include "workbench.hpp"

namespace e::ide {
namespace {
QRegularExpression pattern(const Str &term, bool exact, bool word) {
    auto escaped = QRegularExpression::escape(term);
    auto symbol = Str("[\\p{L}\\p{M}\\p{N}_$]");
    if (word)
        escaped = "(?<!" + symbol + ")" + escaped + "(?!" + symbol + ")";
    return QRegularExpression(escaped, exact ? QRegularExpression::NoPatternOption
                                             : QRegularExpression::CaseInsensitiveOption);
}
Str shown(Str text) {
    return text.replace("\r\n", "\n").replace('\r', '\n');
}
} // namespace

void Workbench::rememberCopy(const Str &text) {
    // Only text copied in our own source editors is kept, in memory.
    int limit = symbols.settings.clipboardLimit;
    if (!clips || !limit || text.isEmpty() || text.size() > 1024 * 1024)
        return;
    for (int i = clips->count() - 1; i >= 0; --i)
        if (clips->item(i)->data(Qt::UserRole).toString() == text)
            delete clips->takeItem(i);
    auto item = new QListWidgetItem(text.left(220).simplified());
    item->setData(Qt::UserRole, text);
    item->setToolTip(Qt::convertFromPlainText(text.left(500)));
    clips->insertItem(0, item);
    while (clips->count() > limit)
        delete clips->takeItem(clips->count() - 1);
}
void Workbench::setupSearchPages() {
    auto add = [&](const Str &name, int id) {
        auto page = new QListWidget;
        page->setObjectName(name);
        page->setUniformItemSizes(true);
        page->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        page->setTextElideMode(Qt::ElideNone);
        bottom->addTab(page, art().strip(148, id), name);
        return page;
    };
    for (int i = 0; i < 2; ++i) {
        auto list = results[i] = add("搜寻" + Str::number(i + 1), i + 5);
        connect(list, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
            auto path = item->data(Qt::UserRole).toString();
            if (!project.files.contains(path) && !libraryOrigins.contains(path))
                return;
            rememberPosition();
            activate(path);
            if (currentFile() != path)
                return;
            if (auto page = editor()) {
                int offset = item->data(Qt::UserRole + 1).toInt();
                auto word = item->data(Qt::UserRole + 2).toString();
                auto text = page->source();
                if (text.midRef(offset, word.size()) != word) {
                    auto left = text.lastIndexOf(word, qMin(text.size() - 1, offset));
                    auto right = text.indexOf(word, offset);
                    if (left < 0 && right < 0) {
                        statusBar()->showMessage("匹配项已更改，请重新搜寻。", 3500);
                        return;
                    }
                    offset = right < 0 || (left >= 0 && offset - left <= right - offset) ? left : right;
                }
                page->selectRange(offset, word.size());
                sourceView->setChecked(page->currentIndex() == 1);
            }
        });
    }
    clips = add("剪辑历史", 7);
    connect(clips, &QListWidget::itemActivated, this, [this](QListWidgetItem *item) {
        if (auto e = editor()) {
            e->textEdit()->setFocus();
            e->pasteText(item->data(Qt::UserRole).toString());
        }
    });
    clips->setContextMenuPolicy(Qt::ActionsContextMenu);
    auto remove = new QAction("删除这条记录", clips);
    remove->setShortcut(QKeySequence(Qt::Key_Delete));
    remove->setShortcutContext(Qt::WidgetShortcut);
    connect(remove, &QAction::triggered, clips, [this] { delete clips->takeItem(clips->currentRow()); });
    clips->addAction(remove);
    auto clear = new QAction("清空剪辑历史", clips);
    connect(clear, &QAction::triggered, clips, &QListWidget::clear);
    clips->addAction(clear);
}

void Workbench::findNext(bool backward, bool replace) {
    if (search.term.isEmpty()) {
        findText(false, replace);
        return;
    }
    if (!editor())
        codeView();
    auto e = editor();
    if (!e)
        return;
    e->commit();
    auto edit = e->textEdit();
    auto c = edit->textCursor();
    auto re = pattern(search.term, search.exact, search.word);
    if (replace && c.hasSelection() && !edit->isReadOnly()) {
        auto m = re.match(e->source(), c.selectionStart(), QRegularExpression::NormalMatch,
                          QRegularExpression::AnchoredMatchOption);
        if (m.hasMatch() && m.capturedEnd() == c.selectionEnd()) {
            c.insertText(search.replacement);
            edit->setTextCursor(c);
        }
    }
    const auto current = currentFile();
    auto paths = search.all ? project.editableSources() : QStringList{current};
    // Look past the current selection first. Search unopened files without
    // opening tabs, then wrap through the other side of the starting file.
    int origin = paths.indexOf(current);
    const bool fromCursor = origin >= 0;
    if (!fromCursor)
        origin = backward ? paths.size() - 1 : 0;
    for (int pass = 0; pass < paths.size() + int(fromCursor); ++pass) {
        int index = origin + (backward ? -pass : pass);
        bool wrapped = index < 0 || index >= paths.size();
        const auto &path = paths.at((index + paths.size()) % paths.size());
        auto page = editorFor(path);
        auto source = page ? page->source() : shown(utf8(project.files.value(path)));
        int start = fromCursor && !pass && !backward ? c.selectionEnd() : 0;
        int end = fromCursor && !pass && backward ? c.selectionStart() : source.size();
        QRegularExpressionMatch match;
        if (backward) {
            auto all = re.globalMatch(source);
            while (all.hasNext()) {
                auto next = all.next();
                if (next.capturedEnd() > end)
                    break;
                match = next;
            }
        } else
            match = re.match(source, start);
        if (!match.hasMatch())
            continue;
        rememberPosition();
        if (path != current)
            activate(path);
        if (auto target = editor()) {
            target->selectRange(match.capturedStart(), match.capturedLength());
            sourceView->setChecked(target->currentIndex() == 1);
        }
        if (wrapped)
            statusBar()->showMessage(backward ? "已到达开头，从末尾继续寻找" : "已到达末尾，从开头继续寻找",
                                     2500);
        return;
    }
    statusBar()->showMessage("没有找到 “" + search.term + "”", 3500);
}

int Workbench::findAll(bool replace) {
    if (search.term.isEmpty() || (!search.all && !editor()))
        return 0;
    sync();
    auto re = pattern(search.term, search.exact, search.word);
    auto output = results[search.output];
    output->clear();
    int count = 0, files = 0;
    auto initial = currentFile();
    auto paths = search.all ? project.editableSources() : QStringList{currentFile()};
    auto active = docs->currentWidget();
    for (const auto &file : paths) {
        auto page = editorFor(file);
        auto source = page ? page->source() : shown(utf8(project.files.value(file)));
        auto hits = re.globalMatch(source);
        int at = 0, line = 1;
        QVector<QPair<int, int>> locations;
        while (hits.hasNext()) {
            auto m = hits.next();
            int n = m.capturedStart();
            if (replace)
                locations.append({n, m.capturedLength()});
            if (!replace && count < 20000) {
                line += source.midRef(at, n - at).count('\n');
                at = n;
                int begin = n ? source.lastIndexOf('\n', n - 1) + 1 : 0;
                int end = source.indexOf('\n', n);
                if (end < 0)
                    end = source.size();
                auto label = Str("%1(%2, %3)    %4")
                                 .arg(file)
                                 .arg(line)
                                 .arg(n - begin + 1)
                                 .arg(source.mid(begin, qMin(1000, end - begin)).trimmed());
                auto item = new QListWidgetItem(label, output);
                item->setData(Qt::UserRole, file);
                item->setData(Qt::UserRole + 1, n);
                item->setData(Qt::UserRole + 2, m.captured());
            }
            ++count;
        }
        if (!replace || locations.isEmpty())
            continue;
        if (!page) {
            activate(file);
            page = editor();
        }
        if (!page || page->textEdit()->isReadOnly()) {
            count -= locations.size();
            output->addItem(file + "    只读，已跳过");
            continue;
        }
        QTextCursor c(page->textEdit()->document());
        c.beginEditBlock();
        for (auto it = locations.crbegin(); it != locations.crend(); ++it) {
            c.setPosition(it->first);
            c.setPosition(it->first + it->second, QTextCursor::KeepAnchor);
            c.insertText(search.replacement);
        }
        c.endEditBlock();
        ++files;
    }
    if (replace) {
        if (initial != currentFile() && active)
            docs->setCurrentWidget(active);
        output->addItem(Str("已在 %1 个文件中替换 %2 处。可在各源码页撤销。").arg(files).arg(count));
    } else if (!count)
        output->addItem("未找到匹配项。");
    else if (count > output->count())
        output->addItem(Str("共找到 %1 处，仅显示前 20000 处。").arg(count));
    showBottom->setChecked(true);
    outputPane->show();
    bottom->setCurrentWidget(output);
    statusBar()->showMessage(Str("%1 处匹配").arg(count), 4000);
    return count;
}

void Workbench::findText(bool all, bool replace) {
    if (searchPanel)
        searchPanel->close();
    auto panel = new QDialog(this);
    searchPanel = panel;
    panel->setAttribute(Qt::WA_DeleteOnClose);
    panel->setWindowTitle(replace ? "寻找替换" : all ? "整体搜寻" : "开始寻找");
    panel->setObjectName("findDialog");
    auto layout = new QGridLayout(panel);
    auto term = new QLineEdit(search.term, panel);
    if (auto page = editor()) {
        auto value = page->currentWord();
        if (!value.isEmpty() && !value.contains(QChar::ParagraphSeparator))
            term->setText(value);
    }
    term->setObjectName("findText");
    term->setMinimumWidth(260);
    auto value = new QLineEdit(search.replacement, panel);
    value->setObjectName("replaceText");
    value->setVisible(replace);
    auto addField = [&](int row, const Str &name, QWidget *edit) {
        auto label = new QLabel(name);
        label->setBuddy(edit);
        layout->addWidget(label, row, 0);
        layout->addWidget(edit, row, 1, 1, 2);
    };
    addField(0, "寻找内容(&F)", term);
    if (replace)
        addField(1, "替换为(&R)", value);
    auto range = new QComboBox;
    range->addItems({"当前源码", "整个程序"});
    range->setCurrentIndex(all);
    auto target = new QComboBox;
    target->addItems({"搜寻1", "搜寻2"});
    target->setCurrentIndex(search.output);
    layout->addWidget(new QLabel("范围"), 2, 0);
    layout->addWidget(range, 2, 1);
    layout->addWidget(target, 2, 2);
    auto exact = new QCheckBox("区分大小写");
    exact->setChecked(search.exact);
    auto word = new QCheckBox("全字匹配");
    word->setChecked(search.word);
    layout->addWidget(exact, 3, 1);
    layout->addWidget(word, 3, 2);
    auto actions = new QVBoxLayout;
    layout->addLayout(actions, 0, 3, 5, 1);
    auto action = [=](const Str &name, auto work) {
        auto btn = new QPushButton(name);
        actions->addWidget(btn);
        btn->setAutoDefault(false);
        connect(btn, &QPushButton::clicked, panel, [=] {
            if (term->text().isEmpty()) {
                term->setFocus();
                return;
            }
            this->search = {term->text(),
                            value->text(),
                            exact->isChecked(),
                            word->isChecked(),
                            range->currentIndex() == 1,
                            target->currentIndex()};
            guarded(work);
        });
        return btn;
    };
    auto next = action("寻找下一个(&N)", [this] { findNext(); });
    action("寻找上一个(&P)", [this] { findNext(true); });
    auto every = action("全部搜寻(&A)", [this] { findAll(false); });
    if (replace) {
        action("替换(&R)", [this] { findNext(false, true); });
        action("全部替换(&L)", [this] { findAll(true); });
    }
    auto close = new QPushButton("关闭");
    actions->addWidget(close);
    connect(close, &QPushButton::clicked, panel, &QDialog::close);
    (all ? every : next)->setDefault(true);
    panel->show();
    term->selectAll();
    term->setFocus();
}
} // namespace e::ide
