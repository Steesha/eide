#include "workbench.hpp"
#include "native_source.hpp"

namespace e::ide {
Str Workbench::currentFile() const {
    auto page = docs->currentWidget();
    return page ? page->property("path").toString() : Str();
}

Designer *Workbench::designer() const {
    return designers.value(currentFile());
}
void Workbench::activate(const Str &file, int line) {
    if (libraryOrigins.contains(file)) {
        guarded([&] {
            openImplementation(file, libraryOrigins.value(file), line, libraryProjects.value(file));
        });
        return;
    }
    if (file.isEmpty() || !project.files.contains(file))
        return;
    QWidget *page = editors.value(file);
    if (!page)
        page = designers.value(file);
    if (!page) {
        bool form = project.paths("窗口").contains(file);
        if (form) {
            auto d = new Designer(json(project.files.value(file)));
            designers.insert(file, d);
            d->resource = [this](const Str &ref) {
                return project.files.value(ref);
            };
            d->changed = [this, file, d] {
                project.files[file] = dump(d->data());
                symbols.updateForms(project);
                dirty();
            };
            d->selectionChanged = [this, d] {
                if (d == designer()) {
                    left->setCurrentIndex(2);
                    refreshProps();
                }
            };
            d->toolDone = [this] {
                tools->button(0)->setChecked(true);
            };
            d->editEvent = [this](Str ev) {
                guarded([&] { goToEvent(ev); });
            };
            page = d;
        } else if (project.editableSources().contains(file)) {
            auto e = new Editor(file, utf8(project.files.value(file)), &symbols);
            e->restoreFolds(legacyFolds(project, file));
            e->setBreakpoints(breakpoints.value(file));
            e->setBreakpointConditions(conditions.value(file));
            e->setBookmarks(savedBookmarks.take(file));
            e->breakpointsChanged = [this] {
                updateBreakpoints();
            };
            linkEditor(e);
            editors.insert(file, e);
            connect(e->textEdit()->document(), &QTextDocument::contentsChange, this,
                    [this](int, int removed, int added) {
                        if (removed || added)
                            dirty();
                    });
            page = e;
        } else if (project.paths("资源").contains(file)) {
            auto data = project.files[file];
            QByteArray info = Str("%1    %2 字节").arg(file).arg(data.size()).toUtf8();
            QImage img;
            if (data.size() <= 16 * 1024 * 1024)
                img = QImage::fromData(data);
            if (!img.isNull()) {
                QDialog dialog(this);
                dialog.setWindowTitle(Str::fromUtf8(info));
                auto box = new QVBoxLayout(&dialog);
                auto picture = new QLabel;
                picture->setPixmap(QPixmap::fromImage(img.scaled(
                    img.size().boundedTo({800, 540}), Qt::KeepAspectRatio, Qt::SmoothTransformation)));
                box->addWidget(picture);
                dialog.exec();
            } else
                showInfo(Str::fromUtf8(info));
            return;
        } else {
            showInfo(utf8(project.files[file]));
            return;
        }
        page->setProperty("path", file);
        docs->addTab(page, art().strip(146, form ? 2 : 1), display(file));
    }
    docs->setCurrentWidget(page);
    if (auto e = editor()) {
        if (line)
            e->go(line);
        e->currentWidget()->setFocus();
    } else
        page->setFocus();
}
void Workbench::removePage(int i) {
    if (i < 0)
        return;
    auto page = docs->widget(i);
    auto key = page->property("path").toString();
    if (!libraryPages.remove(key))
        sync();
    if (auto e = editors.value(key)) {
        breakpoints[key] = e->breakpoints();
        conditions[key] = e->breakpointConditions();
        savedBookmarks[key] = e->bookmarkLines();
        symbols.update(key, e->source());
    }
    editors.remove(key);
    designers.remove(key);
    docs->removeTab(i);
    page->deleteLater();
}
void Workbench::activePage() {
    auto d = designer();
    if (auto bar = findChild<QToolBar *>("layoutTools"))
        bar->setEnabled(d);
    previewAction->setEnabled(d);
    topAction->setEnabled(d);
    palettePane->setVisible(d && showPalette->isChecked());
    showPalette->setEnabled(projectOpen && (d || !project.paths("窗口").isEmpty()));
    if (d) {
        d->setTool({});
        tools->button(0)->setChecked(true);
        left->setCurrentIndex(2);
        refreshProps();
    } else if (left->currentIndex() == 2)
        left->setCurrentIndex(1);
    sourceView->setChecked(editor() && editor()->currentIndex() == 1);
    sourceView->setEnabled(!libraryPages.contains(currentFile()) || !nativeSourceFile(currentFile()));
    const auto reading = libraryPages.contains(currentFile());
    for (auto action : writingActions)
        action->setEnabled(projectOpen && !reading);
    deleteLineAction->setEnabled(projectOpen && !reading && !stopAction->isEnabled());
    updateNavigation();
    updateTitle();
}
void Workbench::updateNavigation(bool rebuild) {
    auto file = currentFile();
    int index = files->findData(file);
    auto e = editor();
    if (!e) {
        files->setCurrentIndex(index);
        procedures->clear();
        if (auto d = designer()) {
            procedures->addItem(d->data()["名称"].toString(), -1);
            for (auto item : d->data()["组件"].toArray())
                procedures->addItem(item.toObject()["名称"].toString(), procedures->count() - 1);
            procedures->setCurrentIndex(d->selectedIndex() + 1);
        }
        return;
    }
    int line = e->textEdit()->textCursor().blockNumber() + 1;
    while (index >= 0 && index + 1 < files->count() && files->itemData(index + 1) == file &&
           files->itemData(index + 1, Qt::UserRole + 1).toInt() <= line)
        ++index;
    if (rebuild || files->currentIndex() != index) {
        files->setCurrentIndex(index);
        procedures->clear();
        auto unit = files->itemData(index, Qt::UserRole + 1).toInt() ? files->itemText(index) : Str{};
        for (const auto &s : activeSymbols().fileSymbols(file))
            if (s.category == "子程序" && (unit.isEmpty() || s.unit == unit))
                procedures->addItem(s.name, s.line);
    }
    int method = procedures->count() - 1;
    while (method > 0 && procedures->itemData(method).toInt() > line)
        --method;
    procedures->setCurrentIndex(method);
}
std::optional<Symbol> Workbench::sourceUnit(const Str &name, bool opening) const {
    // One .ecc may contain multiple declarations. The form names its unit,
    // independently of the file name, additional fields or whitespace.
    std::optional<Symbol> requested, first, code;
    bool hasWindowCode = false;
    auto entry = project.index.value("初始化子程序").toString("_启动子程序");
    for (auto &file : project.editableSources()) {
        std::optional<Symbol> unit;
        for (auto &s : symbols.fileSymbols(file)) {
            if (s.category == "程序集" || s.category == "类") {
                unit = s;
                if (!first)
                    first = s;
                if (!name.isEmpty() && !name.compare(s.name, Qt::CaseInsensitive)) {
                    if (!opening)
                        return s;
                    requested = s;
                }
            } else if (s.category == "子程序" && unit) {
                if (requested && requested->file == unit->file && requested->line == unit->line)
                    hasWindowCode = true;
                if (!code)
                    code = unit;
                if (opening && s.owner.isEmpty() && !s.name.compare(entry, Qt::CaseInsensitive))
                    return unit;
            }
        }
    }
    if (!opening && !name.isEmpty())
        return {};
    if (hasWindowCode)
        return requested;
    if (code)
        return code;
    return requested ? requested : first;
}
void Workbench::codeView(bool plain) {
    if (!editor()) {
        auto name = designer() ? designer()->data()["程序集"].toString() : Str();
        if (reindex.isActive())
            refreshIndex();
        auto unit = sourceUnit(name);
        require(name.isEmpty() || unit.has_value(), "没有找到窗口对应的程序集 " + name);
        if (unit) {
            auto page = editors.value(unit->file);
            bool here = page && !page->currentUnit().compare(unit->name, Qt::CaseInsensitive);
            activate(unit->file, here ? 0 : unit->line);
        } else
            activate(project.editableSources().value(0));
    }
    if (auto e = editor()) {
        e->showSource(plain);
        sourceView->setChecked(e->currentIndex() == 1);
    }
}
void Workbench::formView() {
    auto forms = project.paths("窗口");
    if (forms.isEmpty() || designer())
        return;
    auto target = forms.first();
    auto unit = editor() ? editor()->currentUnit() : display(currentFile());
    for (auto &f : forms)
        if (!json(project.files[f])["程序集"].toString().compare(unit, Qt::CaseInsensitive)) {
            target = f;
            break;
        }
    activate(target);
}
void Workbench::goToEvent(const Str &event) {
    auto d = designer();
    if (!d || event.isEmpty())
        return;
    auto name = "_" + d->selected()["名称"].toString() + "_" + event;
    auto kind = d->selected()["类型"].toString("窗口");
    Library::Signature prototype;
    for (const auto &dep : dependencies.items) {
        int id = dep.library.types.indexOf(kind) + 1;
        if (id > 0) {
            prototype = dep.library.eventSignature(id, event);
            break;
        }
    }
    auto unit = d->data()["程序集"].toString();
    codeView();
    if (auto e = editor()) {
        e->selectMethod(name, prototype, unit);
    }
}

void Workbench::rememberPosition() {
    if (auto e = editor()) {
        Visit pos{currentFile(), e->location()};
        if (!history.isEmpty() && history.last().file == pos.file &&
            history.last().location.position() == pos.location.position() &&
            history.last().location.argument == pos.location.argument)
            return;
        history.append(pos);
        if (history.size() > 128)
            history.removeFirst();
    }
}
void Workbench::returnToPosition() {
    while (!history.isEmpty()) {
        auto visit = history.takeLast();
        if (!project.files.contains(visit.file) && !libraryOrigins.contains(visit.file))
            continue;
        activate(visit.file);
        if (currentFile() != visit.file)
            continue;
        if (auto e = editor())
            e->restore(visit.location);
        return;
    }
}
} // namespace e::ide
