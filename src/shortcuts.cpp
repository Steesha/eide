#include "workbench.hpp"
#include <QtPrintSupport/QPrintDialog>
#include <QtPrintSupport/QPrinter>

namespace e::ide {
namespace {
Str libraryHelp(const Str &title, const Str &doc) {
    if (doc.isEmpty())
        return title;
    return doc.startsWith(title + " ") ? doc : title + "\n" + doc;
}
int chooseEntry(QWidget *parent, const Str &id, const Str &title, const QStringList &lines,
                const Str &initial = {}) {
    QDialog dialog(parent);
    dialog.setWindowTitle(title);
    dialog.setObjectName(id);
    auto layout = new QVBoxLayout(&dialog);
    auto query = new QLineEdit(initial);
    query->setPlaceholderText("输入名称或关键字");
    query->selectAll();
    layout->addWidget(query);
    auto list = new QListView;
    list->setEditTriggers(QAbstractItemView::NoEditTriggers);
    list->setUniformItemSizes(true);
    list->setTextElideMode(Qt::ElideNone);
    auto filter = new QSortFilterProxyModel(list);
    filter->setSourceModel(new QStringListModel(lines, filter));
    filter->setFilterCaseSensitivity(Qt::CaseInsensitive);
    list->setModel(filter);
    layout->addWidget(list);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto ok = buttons->button(QDialogButtonBox::Ok);
    ok->setText("跳转(&J)");
    ok->setDefault(true);
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    auto search = [=] {
        filter->setFilterFixedString(query->text().trimmed());
        auto first = filter->index(0, 0);
        list->setCurrentIndex(first);
        ok->setEnabled(first.isValid());
    };
    QObject::connect(query, &QLineEdit::textChanged, &dialog, search);
    QObject::connect(list, &QListView::activated, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    search();
    dialog.resize(530, 350);
    if (!dialog.exec())
        return -1;
    return filter->mapToSource(list->currentIndex()).row();
}
} // namespace
void Workbench::applyShortcuts() {
    const bool classic = symbols.settings.classicShortcuts;
    for (auto &binding : shortcuts)
        binding.action->setShortcuts(classic ? binding.classic : binding.previous);
    // F10 deletes a source row while editing and steps only during a pause.
    QList<QKeySequence> over;
    if (classic)
        over << QKeySequence("F8");
    if (paused)
        over << QKeySequence("F10");
    else if (!classic)
        over << QKeySequence("Ctrl+F10");
    stepOverAction->setShortcuts(over);
}
void Workbench::chooseBookmark() {
    QVector<QPair<Str, int>> destinations;
    QStringList labels;
    for (auto &file : project.editableSources()) {
        auto page = editors.value(file);
        auto lines = page ? page->bookmarkLines() : savedBookmarks.value(file);
        if (lines.isEmpty())
            continue;
        auto text = (page ? page->source() : utf8(project.files.value(file))).split('\n');
        for (auto line : lines) {
            auto number = page ? page->displayedLine(line) : line;
            labels << file + "    " + (page ? "第 " : "源码第 ") + Str::number(number) + " 行    " +
                          text.value(line - 1).trimmed();
            destinations.append({file, line});
        }
    }
    if (labels.isEmpty()) {
        showInfo("还没有书签。按 Ctrl+F6 在当前行设置书签。");
        return;
    }
    int selected = chooseEntry(this, "bookmarks", "书签跳转", labels);
    if (selected < 0)
        return;
    rememberPosition();
    activate(destinations[selected].first, destinations[selected].second);
}
void Workbench::findLibrarySymbol() {
    QStringList names;
    QVector<QPersistentModelIndex> targets;
    auto model = libraries->model();
    std::function<void(QModelIndex, const Str &)> append = [&](QModelIndex parent, const Str &group) {
        for (int row = 0; row < model->rowCount(parent); ++row) {
            auto index = model->index(row, 0, parent);
            auto name = index.data().toString();
            names << name + "    " + group;
            targets << QPersistentModelIndex(index);
            if (model->hasChildren(index))
                append(index, group.isEmpty() ? name : group + " / " + name);
        }
    };
    append({}, {});
    if (names.isEmpty()) {
        showInfo("当前工程没有可浏览的支持库和模块。");
        return;
    }
    auto word = editor() ? editor()->currentWord() : Str{};
    int n = chooseEntry(this, "librarySearch", "在模块及支持库中查找", names, word);
    if (n < 0 || !targets[n].isValid())
        return;
    showLeft->setChecked(true);
    leftPane->show();
    left->setCurrentWidget(libraries);
    auto index = targets[n];
    for (auto p = index.parent(); p.isValid(); p = p.parent())
        libraries->expand(p);
    libraries->setCurrentIndex(index);
    libraries->scrollTo(index, QAbstractItemView::PositionAtCenter);
    libraries->setFocus();
    auto doc = index.data(Qt::UserRole).toString();
    if (!doc.isEmpty())
        showInfo(libraryHelp(index.data().toString(), doc));
}
void Workbench::quickHelp() {
    if (libraries->hasFocus() && libraries->currentItem()) {
        auto item = libraries->currentItem();
        showInfo(libraryHelp(item->text(0), item->data(0, Qt::UserRole).toString()));
        return;
    }
    if (auto e = editor()) {
        auto cursor = e->textEdit()->textCursor();
        auto text = cursor.block().text();
        int n = cursor.blockNumber() + 1, column = cursor.positionInBlock();
        auto &names = activeSymbols();
        names.update(currentFile(), e->source());
        auto definition = names.lookup(currentFile(), n, text, column, true, true);
        if (!definition.entries.isEmpty()) {
            showInfo(definition.entries.first().description());
            return;
        }
        auto call = names.lookup(currentFile(), n, text, column, true);
        if (!call.signature.isEmpty()) {
            showInfo(call.signature + "\n" + call.parameterHelp);
            return;
        }
    } else if (auto d = designer()) {
        auto type = d->selected()["类型"].toString("窗口");
        auto entries = libraries->findItems(type, Qt::MatchExactly | Qt::MatchRecursive);
        for (auto item : entries) {
            auto doc = item->data(0, Qt::UserRole).toString();
            if (!doc.isEmpty()) {
                showInfo(libraryHelp(type, doc));
                return;
            }
        }
    }
    showInfo("请将光标移至命令、属性、变量或子程序名上。也可以用“工具 → 在模块及支持库中查找”。");
}
void Workbench::insertFileName() {
    QPointer<Editor> page = editor();
    if (!page) {
        showInfo("请先打开源码页。");
        return;
    }
    auto file = QFileDialog::getOpenFileName(this, "插入文件名", QFileInfo(path).absolutePath());
    if (page && !file.isEmpty())
        page->insertText(quote(QDir::toNativeSeparators(file)));
}
void Workbench::printSource() {
    auto e = editor();
    if (!e) {
        showInfo("请先打开要打印的源码页。");
        return;
    }
    QTextDocument doc;
    doc.setDefaultFont(e->textEdit()->font());
    doc.setPlainText(e->source());
    QPrinter printer(QPrinter::HighResolution);
    printer.setDocName(currentFile());
    QPrintDialog dialog(&printer, this);
    dialog.setWindowTitle("打印源码");
    if (dialog.exec() == QDialog::Accepted)
        doc.print(&printer);
}
} // namespace e::ide
