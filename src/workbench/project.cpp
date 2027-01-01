#include "workbench.hpp"
#include "workbench/progress.hpp"

namespace e::ide {
namespace {
bool validSupportName(const Str &name) {
    return !name.isEmpty() && name.size() <= 128 && name == safeName(name) &&
           !name.contains(QRegularExpression("[,，\\s]"));
}
Str droppedFile(const QMimeData &data) {
    auto urls = data.urls();
    if (urls.size() != 1 || !urls.first().isLocalFile())
        return {};
    QFileInfo file(urls.first().toLocalFile());
    if (file.isDir()) {
        auto entries =
            QDir(file.absoluteFilePath()).entryInfoList({"*.eproj"}, QDir::Files | QDir::Readable);
        if (entries.size() != 1)
            return {};
        file = entries.first();
    }
    static const QStringList formats{"e", "ec", "ecc", "eproj"};
    if (!file.isFile() || !file.isReadable() || !formats.contains(file.suffix(), Qt::CaseInsensitive))
        return {};
    return file.absoluteFilePath();
}
} // namespace

void Workbench::updateTitle() {
    Str state = paused ? " [运行暂停]"
                : stopAction->isEnabled()
                    ? ((launching || cmake.task != CMakeTask::Idle) ? " [正在编译]" : " [正在运行]")
                    : "";
    if (!projectOpen) {
        setWindowTitle("易语言");
        return;
    }
    setWindowTitle(project.index["名称"].toString() + (modified ? " *" : "") +
                   (isSupport(project) ? " [支持库]" : "") + state + " - 易语言  [" +
                   (currentFile().isEmpty() ? "程序" : display(currentFile())) + "]");
}
void Workbench::dirty() {
    if (!projectOpen)
        return;
    ++revision;
    modified = true;
    updateTitle();
    reindex.start();
}
void Workbench::sync(bool commit, const Str &only) {
    for (auto it = editors.cbegin(); it != editors.cend(); ++it) {
        if (!only.isEmpty() && only != it.key())
            continue;
        auto e = it.value();
        if (commit)
            e->commit();
        // The document's clean mark belongs to Qt's undo stack. A previous
        // sync may already have staged an edit which the user has since undone.
        auto &bytes = project.files[it.key()];
        auto old = utf8(bytes);
        bool crlf = old.contains("\r\n");
        auto text = e->source();
        if (old.replace("\r\n", "\n").replace('\r', '\n') != text) {
            if (crlf)
                text.replace("\n", "\r\n");
            bytes = (bytes.startsWith("\xef\xbb\xbf") ? Bytes("\xef\xbb\xbf") : Bytes{}) + text.toUtf8();
        }
    }
}
void Workbench::clearProject() {
    stopMcp();
    ++revision;
    scanPending = false;
    projectOpen = false;
    targetMenu->setEnabled(false);
    projectActions->setEnabled(false);
    findChild<QToolBar *>("navigationTools")->setEnabled(false);
    reindex.stop();
    history.clear();
    {
        QSignalBlocker block(docs);
        while (docs->count()) {
            auto page = docs->widget(0);
            docs->removeTab(0);
            page->deleteLater();
        }
    }
    editors.clear();
    designers.clear();
    libraryPages.clear();
    libraryOrigins.clear();
    libraryProjects.clear();
    libraryCommands.clear();
    conditions.clear();
    savedBookmarks.clear();
    breakpoints.clear();
    watches->clear();
    updateWatches();
    project = Project{};
    path.clear();
    modified = false;
    resetCMake();
    auto prefs = symbols.settings;
    symbols = CompletionIndex{};
    symbols.settings = prefs;
    dependencies = Dependencies{};
    platforms->clear();
    platforms->setToolTip({});
    statusBar()->clearMessage();
    files->clear();
    procedures->clear();
    program->clear();
    libraries->clear();
    objects->clear();
    events->clear();
    {
        QSignalBlocker quiet(props);
        props->setRowCount(0);
    }
    search = Search{};
    log->clear();
    hint->clear();
    results[0]->clear();
    results[1]->clear();
    bottom->setCurrentIndex(0);
    if (searchPanel)
        searchPanel->close();
    runArguments.clear();
    activePage();
}
void Workbench::closeProject() {
    if (projectOpen && canClose())
        clearProject();
}
void Workbench::setProject(Project p, Str file, PreparedLibrary *prepared) {
    if (!prepared)
        p.validate();
    const auto target = MacroTarget::projectDefault(p);
    clearProject();
    project = std::move(p);
    path = std::move(file);
    projectOpen = true;
    if (!path.isEmpty())
        project.entryPath = QFileInfo(path).absoluteFilePath();
    changeBuildTarget(target);
    resetCMake();
    projectActions->setEnabled(true);
    findChild<QAction *>("exportOriginal")->setEnabled(!isSupport(project));
    findChild<QAction *>("recoverModule")->setEnabled(originalFormat(project) == LegacyFormat::Module);
    findChild<QAction *>("compileModule")->setEnabled(!isSupport(project));
    findChild<QAction *>("insertWindow")->setEnabled(!isSupport(project));
    findChild<QAction *>("runArguments")->setEnabled(runnable());
    buildAction->setToolTip(isSupport(project) ? "直接编译生成目标文件，使用 CMake 构建静态库。"
                            : buildsProgram()
                                ? "编译所选平台的程序，静态链接易语言运行库，Qt 仍使用动态库。"
                                : "选择 Windows x86 时编译为 .ec，其他目标生成 LLVM 目标文件。");
    findChild<QToolBar *>("navigationTools")->setEnabled(true);
    debugActions(true);
    fillLibrary(prepared);
    refreshIndex();
    openFirstPage();
    left->setCurrentIndex(0);
    updateTitle();
}
void Workbench::openFirstPage() {
    auto forms = project.paths("窗口");
    if (!forms.isEmpty())
        activate(forms.first());
    auto unit = forms.isEmpty() ? Str{} : json(project.files[forms.first()])["程序集"].toString();
    if (auto start = sourceUnit(unit, true))
        activate(start->file, start->line);
    else if (!project.editableSources().isEmpty())
        activate(project.editableSources().first());
    else
        activePage();
}
bool Workbench::focusOrOpen(const Str &file) {
    if (projectOpen && !path.isEmpty() && QFileInfo(file) == QFileInfo(path)) {
        if (!docs->count())
            openFirstPage();
        else if (auto e = editor())
            e->textEdit()->setFocus();
        return true;
    }
    return open(file);
}
bool Workbench::open(const Str &file, bool prompt, bool restoreShare) {
    // Read the replacement first. An invalid drop must leave all open
    // documents, including their undo stacks and dirty flags, untouched.
    auto loaded = background(
        this, "打开工程", file, {"正在读取工程", "正在解析依赖", "正在建立补全索引"}, [file](auto &stage) {
            auto p = e::open(file);
            p.validate();
            stage = 1;
            auto prepared = prepareLibrary(p, MacroTarget::projectDefault(p), [&] { stage = 2; });
            return std::make_pair(std::move(p), std::move(prepared));
        });
    if (!canClose())
        return false;
    setProject(std::move(loaded.first), QFileInfo(file).absoluteFilePath(), &loaded.second);
    if (restoreShare)
        restoreMcp();
    if (prompt && !dependencies.problems().isEmpty())
        manageDependencies(true);
    return true;
}
bool Workbench::canClose() {
    if (!projectOpen)
        return true;
    sync();
    if (modified) {
        QDialog dialog(this);
        dialog.setObjectName("saveChanges");
        dialog.setWindowTitle("易语言");
        auto layout = new QVBoxLayout(&dialog);
        auto prompt = new QLabel("是否保存对“" + project.index.value("名称").toString() + "”的修改？");
        prompt->setTextFormat(Qt::PlainText);
        prompt->setWordWrap(true);
        prompt->setMinimumWidth(315);
        prompt->setMargin(8);
        layout->addWidget(prompt);
        using Buttons = QDialogButtonBox;
        auto buttons = new Buttons(Buttons::Save | Buttons::Discard | Buttons::Cancel);
        layout->addWidget(buttons);
        buttons->button(Buttons::Save)->setText("保存(&S)");
        buttons->button(Buttons::Save)->setDefault(true);
        buttons->button(Buttons::Discard)->setText("不保存(&N)");
        buttons->button(Buttons::Cancel)->setText("取消");
        connect(buttons, &Buttons::clicked, &dialog,
                [&](QAbstractButton *button) { dialog.done(buttons->standardButton(button)); });
        auto action = dialog.exec();
        if (action != Buttons::Discard && (action != Buttons::Save || !save(false)))
            return false;
    }
    if (process.state() != QProcess::NotRunning) {
        if (QMessageBox::question(this, "易语言", "程序仍在运行，是否停止运行？") != QMessageBox::Yes)
            return false;
        stop();
        if (process.state() != QProcess::NotRunning && !process.waitForFinished(5000))
            return false;
    }
    return true;
}
void Workbench::closeEvent(QCloseEvent *event) {
    event->ignore();
    guarded([&] {
        if (canClose())
            event->accept();
    });
}
bool Workbench::eventFilter(QObject *watched, QEvent *event) {
    auto type = event->type();
    if (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)
        return QMainWindow::eventFilter(watched, event);
    // Text edits accept URI lists as plain text themselves. Intercept file
    // drags for this window only, including its editor and designer viewports.
    auto widget = qobject_cast<QWidget *>(watched);
    auto drop = static_cast<QDropEvent *>(event);
    if (!widget || widget->window() != this || !drop->mimeData()->hasUrls())
        return false;
    drop->ignore();
    auto action = drop->possibleActions() & Qt::CopyAction ? Qt::CopyAction : Qt::LinkAction;
    if (!(drop->possibleActions() & action))
        return true;
    auto file = droppedFile(*drop->mimeData());
    if (file.isEmpty())
        return true;
    guarded([&] {
        if (type == QEvent::Drop && !focusOrOpen(file))
            return;
        drop->setDropAction(action);
        drop->accept();
    });
    return true;
}
bool Workbench::canSaveSingleSource() const {
    const QFileInfo file(path);
    if (file.suffix().compare("ecc", Qt::CaseInsensitive) || project.files.size() != 1 ||
        !project.files.contains(file.fileName()))
        return false;
    // Only the default index can be reconstructed by reopening a bare .ecc.
    // A module reference or dependency location needn't add a second file.
    Project single;
    single.index["名称"] = file.completeBaseName();
    single.add("源码", file.fileName(), {});
    return single.index == project.index;
}
bool Workbench::save(bool choose) {
    if (!projectOpen)
        return false;
    sync();
    auto target = path;
    if (!choose && canSaveSingleSource()) {
        saveFile(path, project.files.first());
    } else {
        if (choose || !target.endsWith(".eproj", Qt::CaseInsensitive)) {
            auto name = safeName(project.index["名称"].toString());
            auto folder = QFileDialog::getExistingDirectory(this, "选择保存位置，将在其中新建 “" + name +
                                                                      "” 工程文件夹");
            if (folder.isEmpty())
                return false;
            bool ok;
            name = QInputDialog::getText(this, "另存为工程", "工程名", QLineEdit::Normal, name, &ok);
            if (!ok)
                return false;
            require(!name.isEmpty() && name == safeName(name), "无效的工程名");
            require(!isSupport(project) || validSupportName(name),
                    "支持库名称不能含空白和逗号，最长 128 个字符");
            target = QDir(folder).filePath(name + "/" + name + ".eproj");
            auto copy = project;
            copy.index["名称"] = name;
            Dependencies::rebase(copy, QFileInfo(target).absolutePath());
            copy.write(target);
            project = std::move(copy);
        } else
            project.write(target, true);
        if (path != target) {
            stopMcp();
            path = target;
            project.entryPath = QFileInfo(path).absoluteFilePath();
            resetCMake();
            fillLibrary();
            refreshIndex();
        }
    }
    modified = false;
    updateTitle();
    mcpSaved();
    showInfo("已保存 " + target);
    return true;
}
void Workbench::exportOriginal(LegacyFormat format) {
    require(!isSupport(project), "源码支持库无法导出为 .e 或 .ec。请通过 CMake 构建静态库。");
    sync();
    const auto module =
        (format == LegacyFormat::Preserve ? originalFormat(project) : format) == LegacyFormat::Module;
    const Str ext = module ? ".ec" : ".e";
    const auto title = module                            ? "编译易模块（Windows x86）"
                       : format == LegacyFormat::Program ? "恢复易模块源码"
                                                         : "导出易语言原格式";
    auto name = QFileDialog::getSaveFileName(
        this, title, safeName(project.index["名称"].toString()) + "_导出" + ext, "易语言 (*" + ext + ")");
    if (name.isEmpty())
        return;
    if (!name.endsWith(ext, Qt::CaseInsensitive))
        name += ext;
    require(!QFileInfo::exists(name), "该文件已存在，请使用新文件名以保留原件");
    auto modules = background(this, title, name, {"正在转换 Windows x86 源码", "正在完成导出"},
                              [p = project, lib = libraryPath(path), name, format](auto &stage) {
                                  auto files = saveLegacy(p, name, lib, format);
                                  stage = 1;
                                  return files;
                              });
    auto message = "已导出 " + name +
                   (format == LegacyFormat::Program ? "  原模块未保留的名称使用编号代替。"
                                                    : "  （原版易语言使用 Windows x86 编译）");
    if (!modules.isEmpty())
        message += "\n配套易模块，请与主文件一同保留\n" + modules.join("\n");
    showInfo(message, true);
}
void Workbench::newProject() {
    QDialog dialog(this);
    dialog.setObjectName("newProject");
    dialog.setWindowTitle("新建程序");
    auto layout = new QVBoxLayout(&dialog);
    auto choices = new QListWidget;
    choices->setObjectName("projectTypes");
    for (auto title : {"窗口程序", "控制台程序", "易模块", "支持库"}) {
        auto row = new QListWidgetItem(art().strip(146, choices->count()), title, choices);
        row->setSizeHint({305, 25});
    }
    choices->setCurrentRow(0);
    choices->setFixedHeight(110);
    layout->addWidget(choices);
    auto name = new QLineEdit("未命名");
    name->setObjectName("projectName");
    auto form = new QFormLayout;
    form->addRow("程序名称", name);
    layout->addLayout(form);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto info = new QLabel;
    info->setWordWrap(true);
    layout->addWidget(info);
    auto update = [&] {
        const bool support = choices->currentRow() == 3;
        const bool valid = !support || validSupportName(name->text());
        info->setVisible(support);
        info->setText(valid
                          ? "公开子程序和常量供其他工程引用。直接编译生成目标文件，使用 CMake 构建静态库。"
                          : "请输入有效的支持库名称，不能含空白和逗号，最长 128 个字符。");
        buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
    };
    connect(choices, &QListWidget::currentRowChanged, &dialog, update);
    connect(name, &QLineEdit::textChanged, &dialog, update);
    update();
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    layout->addWidget(buttons);
    if (!dialog.exec() || !canClose())
        return;
    int type = choices->currentRow();
    auto p = type == 3   ? Project::createSupport(name->text())
             : type == 2 ? Project::createModule(name->text())
                         : Project::create(name->text(), type == 0);
    setProject(std::move(p), {});
    if (type == 0)
        formView();
    if (type == 3)
        showInfo("把子程序或常量设为公开，即可由其他工程通过“插入 → 引用源码支持库”使用。\n" +
                 buildAction->toolTip());
}
void Workbench::addSource(bool form) {
    require(!form || !isSupport(project), "支持库工程不支持窗口");
    bool ok;
    auto label = Str(form ? "窗口" : "程序集");
    int n = 1;
    auto names = project.paths(form ? "窗口" : "源码");
    while (std::any_of(names.begin(), names.end(),
                       [&](const Str &f) { return display(f) == label + Str::number(n); }))
        ++n;
    auto name = QInputDialog::getText(this, "插入" + label, label + "名称", QLineEdit::Normal,
                                      label + Str::number(n), &ok);
    if (!ok)
        return;
    require(name.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "名称必须以文字或下划线开头");
    auto unit = form ? name + "程序集" : name;
    auto src = "源码/" + unit + ".ecc";
    auto win = "窗口/" + name + ".efrm";
    require(!project.files.contains(src) && (!form || !project.files.contains(win)), "名称重复 " + name);
    project.add("源码", src, (".版本 2\n.程序集 " + unit + "\n").toUtf8());
    if (form)
        project.add("窗口", win,
                    dump({{"名称", name},
                          {"程序集", unit},
                          {"标题", name},
                          {"左边", 50},
                          {"顶边", 50},
                          {"宽度", 460},
                          {"高度", 300},
                          {"组件", List{}}}));
    dirty();
    refreshIndex();
    activate(form ? win : src);
}
void Workbench::addResource() {
    auto f = QFileDialog::getOpenFileName(this, "置入资源");
    if (f.isEmpty())
        return;
    auto name = display(f);
    name.replace(QRegularExpression("[^\\p{L}\\p{N}_]"), "_");
    if (name.isEmpty() || name.at(0).isNumber())
        name = "资源_" + name;
    bool ok;
    auto id = QInputDialog::getText(this, "置入资源", "资源名称", QLineEdit::Normal, name, &ok);
    if (!ok)
        return;
    require(id.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "无效的资源名称");
    auto ext = QFileInfo(f).suffix().toLower();
    auto file = project.uniquePath("资源", id, "." + (ext.isEmpty() ? "bin" : safeName(ext)));
    project.add("资源", file, readFile(f));
    Str list = "源码/常量资源.ecc";
    if (!project.files.contains(list))
        project.add("源码", list, ".版本 2\n");
    activate(list);
    auto tag = QStringList{"wav", "mp3", "mid"}.contains(ext) ? "声音" : "图片";
    editor()->appendText(declaration(tag, {id, quote(file)}) + "\n");
    dirty();
    refreshIndex();
}
void Workbench::newProcedure() {
    codeView();
    if (!editor())
        return;
    auto n = QInputDialog::getText(this, "插入子程序", "子程序名");
    if (n.isEmpty())
        return;
    require(n.contains(QRegularExpression("^[\\p{L}_][\\p{L}\\p{N}_]*$")), "无效的子程序名称");
    editor()->selectMethod(n);
}
} // namespace e::ide
