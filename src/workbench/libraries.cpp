#include "workbench.hpp"
#include "native_source.hpp"

namespace e::ide {
// A library gets the same editor and navigation gestures as a project page.
// Only this page owns its private declarations and their completion index.
struct Workbench::LibraryPage final : Editor {
    std::unique_ptr<CompletionIndex> names;
    QLabel *banner = nullptr;
    QToolButton *refresh = nullptr;
    Str status, error;
    LibraryPage(const Str &file, const Str &text, const Str &origin, std::unique_ptr<CompletionIndex> index)
        : Editor(file, text, index.get()), names(std::move(index)) {
        auto edit = textEdit();
        edit->setReadOnly(true);
        edit->setUndoRedoEnabled(false);
        edit->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
        edit->setAcceptDrops(false);
        banner = new QLabel(this);
        banner->setObjectName("librarySource");
        banner->setTextFormat(Qt::PlainText);
        auto category = nativeSourceFile(file) ? Str("原生实现    ") : Str("外部支持库    ");
        status =
            category + origin + "    " + QFileInfo(file).fileName() + "    只读    Ctrl+J 跳回先前位置";
        banner->setText(status);
        banner->setToolTip(QDir::toNativeSeparators(file));
        banner->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        banner->setStyleSheet(
            "background:#fffadc;color:#3b3315;padding:3px 7px;border-bottom:1px solid #d7cb9c;");
        auto box = static_cast<QVBoxLayout *>(layout());
        box->setSpacing(0);
        if (nativeSourceFile(file))
            box->insertWidget(0, banner);
        else {
            auto header = new QHBoxLayout;
            header->setSpacing(0);
            header->addWidget(banner, 1);
            refresh = new QToolButton(this);
            refresh->setObjectName("reloadLibrarySource");
            refresh->setFocusPolicy(Qt::NoFocus);
            refresh->setText("刷新支持库");
            refresh->setToolTip("重新读取支持库源码、更新命令和程序树");
            header->addWidget(refresh);
            box->insertLayout(0, header);
        }
    }
    void setUnavailable(const Str &reason) {
        error = reason;
        banner->setText(error.isEmpty() ? status : "当前显示上次读取的版本    " + error);
        banner->setToolTip(error.isEmpty() ? QDir::toNativeSeparators(property("path").toString()) : error);
    }
    void replaceSource(Str next) {
        next.replace("\r\n", "\n").replace('\r', '\n');
        const auto before = source();
        if (before == next)
            return;
        // Preserve QTextCursor positions in the unchanged prefix and suffix,
        // including Ctrl+J history and any expanded arguments on other lines.
        int first = 0, last = before.size(), end = next.size();
        while (first < last && first < end && before[first] == next[first])
            ++first;
        while (last > first && end > first && before[last - 1] == next[end - 1]) {
            --last;
            --end;
        }
        if (first > 0 && before.at(first - 1).isHighSurrogate())
            --first;
        if (end < next.size() && next.at(end).isLowSurrogate()) {
            ++last;
            ++end;
        }
        auto edit = textEdit();
        QSignalBlocker blockSignals(edit);
        auto saved = edit->textCursor();
        auto pos = saved.position();
        auto offset = saved.positionInBlock();
        QTextCursor change(edit->document());
        change.setPosition(first);
        change.setPosition(last, QTextCursor::KeepAnchor);
        change.insertText(next.mid(first, end - first));
        if (pos >= first && pos < last) {
            auto block = edit->document()->findBlock(qMin(first, edit->document()->characterCount() - 1));
            saved.setPosition(block.position() + qMin(offset, block.length() - 1));
        }
        edit->setTextCursor(saved);
        edit->document()->setModified(false);
    }
};
Editor *Workbench::editorFor(const Str &file) const {
    if (auto external = libraryPages.value(file))
        return external;
    return editors.value(file);
}
Editor *Workbench::editor() const {
    return editorFor(currentFile());
}
CompletionIndex &Workbench::activeSymbols() {
    if (auto external = libraryPages.value(currentFile()))
        return *external->names;
    return symbols;
}
CompletionIndex Workbench::librarySymbols(const Str &file, const Str &library, const Str &entry,
                                          Str &text) const {
    QFileInfo info(file);
    if (entry.isEmpty() && nativeSourceFile(file)) {
        if (text.isNull())
            text = utf8(readFile(file));
        CompletionIndex result;
        result.settings = symbols.settings;
        return result;
    }
    require(info.isAbsolute() && info.suffix().compare("ecc", Qt::CaseInsensitive) == 0 && info.isFile() &&
                info.isReadable(),
            "无法读取支持库源码 " + file);
    if (entry.isEmpty()) {
        require(!info.isSymLink(), "无法读取支持库源码 " + file);
        if (text.isNull())
            text = utf8(readFile(file));
        return symbols.forLibrary(file, text);
    }
    // Project::read validates member paths and rejects symlinks. Never open
    // an arbitrary file merely because a private declaration refers to it.
    QFileInfo manifest(entry);
    require(manifest.isAbsolute() && manifest.suffix().compare("eproj", Qt::CaseInsensitive) == 0 &&
                manifest.isFile() && !manifest.isSymLink(),
            "无法读取支持库工程 " + entry);
    auto p = Project::read(entry);
    const auto name = p.index.value("名称").toString().trimmed();
    bool sameProject = !name.compare(library, Qt::CaseInsensitive);
    if (!sameProject) {
        // Compatibility names may only point back to their registered project.
        const auto port = nativeLibrary(library);
        sameProject = !name.isEmpty() && port.sourceModule == name && port.sourceProject == entry;
    }
    require((isSupport(p) || p.isModule()) && sameProject, "工程与命令来源不符 " + entry);
    auto member = QDir(p.root).relativeFilePath(file);
    require(p.editableSources().contains(member), "支持库 " + library + " 未登记此源码文件 " + file);
    if (text.isNull())
        text = utf8(p.files.value(member));
    else
        p.files[member] = text.toUtf8();
    // The library owns its macros and SDK. In particular dependencies of
    // this library are not necessarily available directly to its caller.
    auto refs = Dependencies::inspectTarget(p, buildTarget);
    QVector<Library> sdk;
    for (const auto &d : refs.items)
        if (d.kind == DependencyKind::Library && d.owner.isEmpty() && !d.missing())
            sdk << d.library;
    CompletionIndex result;
    result.settings = symbols.settings;
    result.target = buildTarget;
    result.reset(p, sdk, true);
    for (const auto &module : refs.modules)
        result.addModule(module.project, QFileInfo(module.path).fileName());
    return result;
}
void Workbench::refreshSupport() {
    sync();
    fillLibrary();
    refreshIndex();
}
void Workbench::refreshLibraryPages(bool reload) {
    for (auto it = libraryPages.cbegin(); it != libraryPages.cend(); ++it) {
        auto page = it.value();
        const bool readSource = reload && page->refresh;
        Str text;
        if (!readSource)
            text = page->source();
        try {
            *page->names = librarySymbols(it.key(), libraryOrigins.value(it.key()),
                                          libraryProjects.value(it.key()), text);
            if (readSource) {
                page->replaceSource(text);
                page->setUnavailable({});
            }
        } catch (const Error &problem) {
            // Moving a library must not break the editable project. Keep the
            // displayed snapshot and validate all subsequent jumps anew.
            page->names->settings = symbols.settings;
            if (readSource)
                page->setUnavailable(problem.message);
        }
        page->refreshColors();
    }
}
void Workbench::linkEditor(Editor *e) {
    e->describe = [this](const Str &s) {
        hint->setPlainText(s);
    };
    e->navigate = [this](const Symbol &s) {
        navigate(s);
    };
    e->beforeNavigate = [this] {
        rememberPosition();
    };
    e->goBack = [this] {
        returnToPosition();
    };
    e->showForm = [this] {
        formView();
    };
    e->copied = [this](const Str &value) {
        rememberCopy(value);
    };
    connect(e->textEdit(), &QPlainTextEdit::cursorPositionChanged, this, [this, e] {
        if (editor() == e)
            updateNavigation(false);
    });
}
void Workbench::openImplementation(const Str &file, const Str &library, int line, const Str &entry,
                                   const Symbol *target) {
    auto page = libraryPages.value(file);
    std::unique_ptr<CompletionIndex> names;
    Str source;
    if (!page)
        names = std::make_unique<CompletionIndex>(librarySymbols(file, library, entry, source));
    else {
        require(entry == libraryProjects.value(file), "此文件正在另一个支持库中显示，请先关闭该页。");
        if (target)
            require(page->error.isEmpty(), page->error);
    }
    if (target && !target->nativeName.isEmpty()) {
        require(nativeDefinitionMatches(file, page ? page->source() : source, target->nativeName, line),
                "原生实现与已载入的版本不符，无法定位 " + target->nativeName);
        rememberPosition();
    } else if (target) {
        auto command = target->sourceName.isEmpty() ? target->name : target->sourceName;
        auto category = target->category;
        if (!target->library.isEmpty()) {
            if (category == "命令")
                category = "子程序";
            if (category == "属性")
                category = "成员";
        }
        const auto declarations = (page ? page->names : names)->fileSymbols(file);
        const bool found = std::any_of(declarations.cbegin(), declarations.cend(), [&](const Symbol &s) {
            return s.line == line && s.category == category &&
                   !s.name.compare(command, Qt::CaseInsensitive) &&
                   (category != "成员" || !s.owner.compare(target->owner, Qt::CaseInsensitive));
        });
        require(found, "未在第 " + Str::number(line) + " 行找到" + category + " “" + command +
                           "”。请刷新支持库后重试。");
        rememberPosition();
    }
    if (!page) {
        page = new LibraryPage(file, source, library, std::move(names));
        if (page->refresh)
            connect(page->refresh, &QToolButton::clicked, this,
                    [this] { guarded([this] { refreshSupport(); }); });
        linkEditor(page);
        libraryPages.insert(file, page);
        libraryOrigins.insert(file, library);
        libraryProjects.insert(file, entry);
        page->setProperty("path", file);
        int tab = docs->addTab(page, art().strip(146, 0), display(file) + " [" + library + " · 只读]");
        docs->setTabToolTip(tab, "支持库 " + library + "\n" + QDir::toNativeSeparators(file));
    }
    docs->setCurrentWidget(page);
    if (line > 0)
        page->go(line);
    page->textEdit()->setFocus();
}
void Workbench::navigate(const Symbol &s) {
    if (!s.library.isEmpty()) {
        if (s.file.isEmpty()) {
            showInfo(s.description() + "\n\n支持库 " + s.library + " 未提供此命令的 .ecc 源码。");
            return;
        }
        try {
            openImplementation(s.file, s.library, s.line, s.sourceProject, &s);
        } catch (const Error &e) {
            showInfo(s.description() + "\n\n" + e.message);
        }
        return;
    }
    auto page = currentFile();
    if (libraryPages.contains(page) && !s.file.isEmpty() && QFileInfo(s.file).isAbsolute()) {
        auto entry = libraryProjects.value(page);
        if (entry.isEmpty() && s.nativeName.isEmpty())
            return;
        try {
            openImplementation(s.file, libraryOrigins.value(page), s.line, entry, &s);
        } catch (const Error &e) {
            showInfo(s.description() + "\n\n" + e.message);
        }
        return;
    }
    if (s.imported) {
        auto items = libraries->findItems(s.name, Qt::MatchExactly | Qt::MatchRecursive);
        for (auto item : items) {
            if (item->data(0, Qt::UserRole + 3) != s.unit || item->data(0, Qt::UserRole + 4) != s.owner)
                continue;
            showLeft->setChecked(true);
            leftPane->show();
            left->setCurrentWidget(libraries);
            for (auto p = item->parent(); p; p = p->parent())
                p->setExpanded(true);
            libraries->setCurrentItem(item);
            libraries->scrollToItem(item, QAbstractItemView::PositionAtCenter);
            showInfo(item->data(0, Qt::UserRole).toString());
            break;
        }
        return;
    }
    activate(s.file, s.line);
    if (auto d = designer()) {
        int index = -1;
        if (s.category == "组件") {
            auto controls = d->data()["组件"].toArray();
            for (int i = 0; i < controls.size(); ++i)
                if (controls.at(i).toObject()["名称"] == s.name) {
                    index = i;
                    break;
                }
        }
        d->select(index);
    }
}
} // namespace e::ide
