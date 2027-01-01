#include "workbench.hpp"

namespace e::ide {
namespace {
enum class Reference { Library, Legacy, Source, Module };
Str choose(QWidget *parent, Reference kind, Str folder, const Str &name = {}) {
    auto title = kind == Reference::Module   ? "选择易模块"
                 : kind == Reference::Source ? "选择源码支持库工程"
                                             : "选择支持库";
    const Str source = "源码支持库工程 (*.eproj *.EPROJ)";
    const Str legacy = name.endsWith(".npk", Qt::CaseInsensitive) ? "原版 COM 包装库 (*.npk *.NPK)"
                                                                  : "易语言支持库 (*.fne *.FNE)";
    auto filter =
        kind == Reference::Module
            ? Str("易模块工程和文件 (*.eproj *.EPROJ *.ec *.EC);;源码模块 (*.eproj *.EPROJ);;原版易模块 (*.ec *.EC)")
        : kind == Reference::Source ? source
        : kind == Reference::Legacy ? legacy
                                    : "所有支持库 (*.eproj *.EPROJ *.fne *.FNE);;" + source + ";;" + legacy;
    if (!name.isEmpty())
        folder = QDir(folder).filePath(name);
    return QFileDialog::getOpenFileName(parent, title, folder, filter);
}
Str folder(const Project &p, bool module) {
    auto lib = libraryPath(QDir(p.root).absoluteFilePath("工程.eproj"));
    if (lib.isEmpty())
        return p.root;
    auto path = module ? QDir(lib).absoluteFilePath("../ecom") : lib;
    return QDir(path).exists() ? path : p.root;
}
} // namespace
void Workbench::refreshPlatforms() {
    auto enabled = dependencies.nativeTargets();
    auto missing = dependencies.problems();
    const auto issues = dependencies.problems(buildTarget.name());
    Str text;
    if (buildTarget.name() != MacroTarget::host().name())
        text = issues.isEmpty() ? "目标依赖可用" : "目标依赖未满足    Alt+L";
    else if (!dependencies.preprocessingError.isEmpty())
        text = "本机预处理失败    请查看编译目标";
    else if (!missing.isEmpty())
        text = Str("缺少 %1 项依赖    Alt+L").arg(missing.size());
    else if (enabled.isEmpty())
        text = dependencies.targets.isEmpty() ? "依赖没有共同目标平台" : "缺少 64 位原生实现    Alt+L";
    else if (enabled.size() == allPlatforms().size())
        text = "原生目标    " + enabled.join(" / ");
    else
        text = "仅支持    " + enabled.join(" / ");
    if (dependencies.x86Blocks)
        text += "    含原版 x86 条件块";
    platforms->setText(text + "    编译目标    " + buildTarget.name() + "    ");
    platforms->setStyleSheet(!issues.isEmpty() ? "color:#990000;" : "");
    auto info = dependencies.summary();
    platforms->setToolTip(info.left(1600).toHtmlEscaped().replace("\n", "<br>"));
    // Reindexing also runs while the user is reading command help.
    const auto previous = hint->property("dependencySummary").toString();
    const bool warn = !issues.isEmpty() || dependencies.x86Blocks;
    if ((warn && hint->document()->isEmpty()) ||
        (!previous.isEmpty() && info != previous && hint->toPlainText() == previous))
        hint->setPlainText(info);
    hint->setProperty("dependencySummary", info);
}
void Workbench::addLibrary(bool sourceOnly) {
    auto file = choose(this, sourceOnly ? Reference::Source : Reference::Library,
                       sourceOnly ? project.root : folder(project, false));
    if (file.isEmpty())
        return;
    sync();
    auto next = project;
    Dependencies::addLibrary(next, file);
    if (next.index != project.index || next.files != project.files) {
        project = std::move(next);
        dirty();
    }
    fillLibrary();
    refreshIndex();
    left->setCurrentIndex(0);
    showInfo(dependencies.summary());
}
void Workbench::addModule() {
    auto file = choose(this, Reference::Module, project.root);
    if (file.isEmpty())
        return;
    sync();
    Dependencies::addModule(project, file);
    dirty();
    fillLibrary();
    refreshIndex();
    left->setCurrentIndex(0);
    if (!dependencies.problems().isEmpty())
        manageDependencies(true);
    showInfo(dependencies.summary());
}
bool Workbench::manageDependencies(bool missingOnly, const Str &referenceKey) {
    sync();
    Project draft = project;
    auto local = Dependencies::inspect(draft, buildTarget);
    if (missingOnly && local.problems().isEmpty())
        return true;
    Dependencies deps;
    QDialog dialog(this);
    dialog.setObjectName("dependencies");
    dialog.setWindowTitle(missingOnly ? "请指定支持库或易模块的位置" : "支持库和易模块配置");
    dialog.resize(820, 450);
    auto layout = new QVBoxLayout(&dialog);
    auto targetRow = new QHBoxLayout;
    layout->addLayout(targetRow);
    auto target = new QComboBox;
    target->setObjectName("dependencyTarget");
    auto label = new QLabel("检查目标(&T)");
    label->setBuddy(target);
    targetRow->addWidget(label);
    targetRow->addWidget(target);
    const auto host = MacroTarget::host(), legacy = MacroTarget::legacy();
    target->addItem("本机  " + host.name(), host.name());
    target->addItem(legacy.name(), legacy.name());
    target->addItem("原格式  " + legacy.name() + "（.e / .ec）", "legacy");
    for (const auto &system : allPlatforms())
        for (const auto &cpu : QStringList{"x86_64", "arm64"}) {
            const auto name = system + "-" + cpu;
            if (name != host.name())
                target->addItem(name, name);
        }
    target->addItem("Linux-x86", "Linux-x86");
    target->setCurrentIndex(target->findData(buildTarget.name()));
    targetRow->addWidget(new QLabel("切换检查范围不改变编译目标。"));
    targetRow->addStretch();
    auto message = new QLabel;
    message->setObjectName("dependencyStatus");
    message->setTextFormat(Qt::PlainText);
    message->setWordWrap(true);
    layout->addWidget(message);
    auto table = new QTreeWidget;
    table->setObjectName("references");
    table->setHeaderLabels({"名称", "类型", "目标平台", "文件位置或说明"});
    table->setColumnWidth(0, 178);
    table->setColumnWidth(1, 96);
    table->setColumnWidth(2, 161);
    table->setRootIsDecorated(false);
    table->setUniformRowHeights(true);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setStyleSheet("QTreeWidget::item {height:20px;}");
    layout->addWidget(table, 1);
    auto detail = new QPlainTextEdit;
    detail->setObjectName("dependencyDetails");
    detail->setReadOnly(true);
    detail->setMaximumHeight(85);
    detail->setTabChangesFocus(true);
    layout->addWidget(detail);
    auto bar = new QHBoxLayout;
    layout->addLayout(bar);
    auto button = [&](Str label, Str name) {
        auto b = new QPushButton(label);
        b->setObjectName(name);
        b->setAutoDefault(false);
        bar->addWidget(b);
        return b;
    };
    auto browse = button("定位文件(&L)...", "locate");
    auto addNative = button("内置支持库", "addNativeLibrary");
    auto native = new QMenu(addNative);
    addNative->setMenu(native);
    auto addLib = button("选择支持库...", "addLibrary");
    addLib->setToolTip(
        "为整个工程添加支持库。只在指定分支使用的库请在源码中声明，并用“定位文件”指定位置。");
    auto addSource = button("源码支持库...", "addSourceLibrary");
    addSource->setToolTip("引用 .eproj 支持库工程。公开子程序和常量可直接使用，CMake 会自动构建依赖。");
    auto addModule = button("添加模块工程或 .ec...", "addModule");
    auto remove = button("移除引用", "removeDependency");
    bar->addStretch();
    auto ok = button("确定", "acceptDependencies");
    ok->setDefault(true);
    auto cancel = button("取消", "cancelDependencies");
    connect(ok, &QPushButton::clicked, &dialog, &QDialog::accept);
    connect(cancel, &QPushButton::clicked, &dialog, &QDialog::reject);
    auto selected = [&] {
        return table->currentItem() ? table->currentItem()->data(0, Qt::UserRole).toInt() : -1;
    };
    auto change = [&] {
        int i = selected();
        bool valid = i >= 0 && i < deps.items.size();
        auto d = valid ? deps.items[i] : Dependency{};
        bool source = sourceReference(d);
        browse->setEnabled(valid && !d.builtin && d.kind != DependencyKind::External &&
                           (d.kind == DependencyKind::Library || !d.key.isEmpty()) &&
                           (!source || d.owner.isEmpty()));
        bool canRemove =
            valid && d.owner.isEmpty() && !d.key.isEmpty() && d.kind != DependencyKind::External &&
            (source || (!draft.index.contains("原格式") && d.name.compare("krnln", Qt::CaseInsensitive)));
        remove->setEnabled(canRemove);
        remove->setToolTip(canRemove ? "保留文件，仅移除工程中的引用"
                                     : "旧格式的引用包含固定编号，导出时需要保留");
        QStringList lines;
        if (source) {
            lines
                << "引用 .eproj 源码支持库，CMake 自动构建静态库。可用 Ctrl+B 或 Shift+双击查看公开命令的实现。";
            if (!d.owner.isEmpty())
                lines << "请在引用此库的工程中修改位置。";
        } else if (valid && d.kind == DependencyKind::Library && d.owner.isEmpty() &&
                   (d.key.isEmpty() ? !d.builtin
                                    : draft.files.contains(d.key) &&
                                          json(draft.files.value(d.key))["按源码引用"].toBool())) {
            lines << "此库随源码中的 .支持库 声明生效。“定位文件”只为该声明保存接口和位置。";
            remove->setToolTip(canRemove ? "仅移除接口和定位信息，源码仍保留该声明。"
                                         : "要取消引用，请编辑源码中的 .支持库 声明。");
        }
        if (!d.problem.isEmpty())
            lines << d.problem;
        if (!d.nativeIssue.isEmpty())
            lines << d.nativeIssue;
        lines << d.restrictions;
        if (!d.description.isEmpty())
            lines << d.description;
        if (!d.owner.isEmpty())
            lines << "引用位置    " + d.owner;
        if (!d.requested.isEmpty())
            lines << "所需文件    " + d.requested;
        if (!d.path.isEmpty())
            lines << QDir::toNativeSeparators(d.path);
        if (d.kind == DependencyKind::External)
            lines << d.key;
        if (d.name.endsWith(".npk", Qt::CaseInsensitive))
            lines
                << "定位包装库可恢复原版接口名称。Windows 原生编译支持核心库对象的 COM 自动化调用，不直接加载 .npk 包装库。";
        else if (d.kind == DependencyKind::Library && !source && !d.builtin &&
                 d.library.sourceProject.isEmpty())
            lines << "原版 FNE 使用 Windows x86 接口。识别命令表可用于编辑，运行还需要目标平台的实现。";
        detail->setPlainText(lines.join("\n"));
    };
    auto refresh = [&] {
        const auto selectedTarget = MacroTarget::parse(target->currentData().toString());
        const bool original = selectedTarget.originalFormat;
        const bool current = !original && selectedTarget.name() == buildTarget.name();
        // Keep source and project edits on draft. Only the dependency list
        // (including references in .ec files) follows the selected branch.
        try {
            deps = current ? local : Dependencies::inspectTarget(draft, selectedTarget);
        } catch (const Error &error) {
            deps = Dependencies{};
            deps.preprocessingError = error.message;
        }
        QSignalBlocker updating(table);
        table->clear();
        int firstMissing = -1, requested = -1;
        auto errors = deps.problems();
        int row = 0;
        for (int i = 0; i < deps.items.size(); ++i) {
            const auto &d = deps.items.at(i);
            if (!d.owner.isEmpty() && d.builtin && d.nativeIssue.isEmpty() && d.restrictions.isEmpty())
                continue;
            if (!referenceKey.isEmpty() && d.owner.isEmpty() && d.key == referenceKey)
                requested = row;
            auto location = original && !d.missing() && !d.path.isEmpty() ? QDir::toNativeSeparators(d.path)
                                                                          : d.implementation();
            auto item =
                new QTreeWidgetItem(table, {d.name, sourceReference(d) ? Str("源码支持库") : d.label(),
                                            d.platforms.join("、"), location});
            item->setData(0, Qt::UserRole, i);
            item->setToolTip(3, location);
            item->setIcon(0, art().strip(146, d.kind == DependencyKind::Library  ? 0
                                              : d.kind == DependencyKind::Module ? 2
                                                                                 : 3));
            if (d.missing()) {
                item->setForeground(0, Qt::darkRed);
                item->setForeground(3, Qt::darkRed);
                if (firstMissing < 0)
                    firstMissing = row;
            }
            if (!d.platforms.contains(selectedTarget.system))
                item->setForeground(2, Qt::darkRed);
            if (!original && !d.nativeIssue.isEmpty())
                item->setForeground(3, Qt::darkRed);
            ++row;
        }
        table->setCurrentItem(table->topLevelItem(requested >= 0 ? requested : qMax(0, firstMissing)));
        auto targets = local.nativeTargets();
        auto info =
            current && !original
                ? Str("原生目标    ") + (targets.isEmpty() ? "暂无" : targets.join("、"))
                : "当前检查    " + selectedTarget.name() + (original ? "    原格式导出" : "    原生依赖");
        const auto issues = original ? deps.legacyErrors : deps.problems(selectedTarget.name());
        message->setToolTip(
            (current ? local.summary() : issues.join("\n")).toHtmlEscaped().replace("\n", "<br>"));
        if (!deps.preprocessingError.isEmpty())
            info += "\n" + deps.preprocessingError;
        else if (!errors.isEmpty())
            info +=
                Str("\n有 %1 项依赖尚未定位。双击红色项目选择文件，也可以先编辑源码。").arg(errors.size());
        else if (!issues.isEmpty())
            info += "\n" + issues.first();
        else if (original)
            info += "\n原版易语言按 Windows x86 编译导出的 .e、.ec。";
        else if (current && !local.legacyErrors.isEmpty())
            info += "\n原格式导出受限，请切换到“原格式”查看。";
        else
            info += "\n当前目标的依赖已满足。使用“检查程序”验证目标编译。";
        message->setText(info);
        ok->setText(errors.isEmpty() ? "确定" : "继续编辑");
        change();
    };
    auto apply = [&](const std::function<void(Project &)> &fn) {
        try {
            auto next = draft;
            fn(next);
            auto resolved = Dependencies::inspect(next, buildTarget);
            draft = std::move(next);
            local = std::move(resolved);
            refresh();
        } catch (const Error &e) {
            QMessageBox::warning(&dialog, "依赖配置", e.message);
        }
    };
    connect(target, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, refresh);
    connect(native, &QMenu::aboutToShow, &dialog, [&] {
        native->clear();
        for (auto &name : nativeLibraryNames()) {
            auto lib = nativeLibrary(name);
            if (lib.name.isEmpty())
                continue;
            auto action = native->addAction(lib.caption + "    " + name);
            for (const auto &d : deps.items)
                if (d.owner.isEmpty() && d.kind == DependencyKind::Library &&
                    !d.name.compare(name, Qt::CaseInsensitive))
                    action->setEnabled(false);
            connect(action, &QAction::triggered, &dialog, [&, name] {
                apply([&](Project &next) { Dependencies::addNativeLibrary(next, name); });
            });
        }
    });
    auto locate = [&] {
        int i = selected();
        if (i < 0 || !browse->isEnabled())
            return;
        auto d = deps.items.at(i);
        bool module = d.kind == DependencyKind::Module;
        bool source = sourceReference(d);
        auto name = QFileInfo(d.requested).fileName();
        if (name.isEmpty())
            name = d.name + (source                                         ? ".eproj"
                             : module                                       ? ".ec"
                             : d.name.endsWith(".npk", Qt::CaseInsensitive) ? ""
                                                                            : ".fne");
        auto base =
            source ? QFileInfo(QDir(draft.root), d.requested).absolutePath() : folder(draft, module);
        auto file = choose(&dialog,
                           source   ? Reference::Source
                           : module ? Reference::Module
                                    : Reference::Legacy,
                           QDir(base).exists() ? base : draft.root, name);
        if (!file.isEmpty())
            apply([&](Project &next) { deps.locate(next, i, file); });
    };
    connect(table, &QTreeWidget::currentItemChanged, &dialog, change);
    connect(browse, &QPushButton::clicked, &dialog, locate);
    connect(table, &QTreeWidget::itemDoubleClicked, &dialog, locate);
    connect(addLib, &QPushButton::clicked, &dialog, [&] {
        auto file = choose(&dialog, Reference::Library, folder(draft, false));
        if (!file.isEmpty())
            apply([&](Project &next) { Dependencies::addLibrary(next, file); });
    });
    connect(addSource, &QPushButton::clicked, &dialog, [&] {
        auto file = choose(&dialog, Reference::Source, draft.root);
        if (!file.isEmpty())
            apply([&](Project &next) { Dependencies::addLibrary(next, file); });
    });
    connect(addModule, &QPushButton::clicked, &dialog, [&] {
        auto file = choose(&dialog, Reference::Module, folder(draft, true));
        if (!file.isEmpty())
            apply([&](Project &next) { Dependencies::addModule(next, file); });
    });
    connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (!remove->isEnabled() || selected() < 0)
            return;
        auto d = deps.items.at(selected());
        apply([&](Project &next) {
            if (d.kind == DependencyKind::Module) {
                auto list = next.index.value("模块").toArray();
                list.removeAt(d.key.toInt());
                next.index["模块"] = list;
            } else if (sourceReference(d)) {
                auto list = next.index.value("源码支持库").toArray();
                int index = d.key.section('/', 1).toInt();
                require(index >= 0 && index < list.size(), "需要刷新源码支持库引用");
                list.removeAt(index);
                if (list.isEmpty())
                    next.index.remove("源码支持库");
                else
                    next.index["源码支持库"] = list;
            } else {
                auto paths = next.paths("支持库");
                paths.removeAll(d.key);
                next.files.remove(d.key);
                next.index["支持库"] = List::fromStringList(paths);
            }
        });
    });
    refresh();
    if (!dialog.exec())
        return false;
    if (draft.index != project.index || draft.files != project.files) {
        // The unreconciled source of an imported file can contain numeric
        // placeholders. Re-decode it only while no user edits would be lost.
        if (!modified &&
            (path.endsWith(".e", Qt::CaseInsensitive) || path.endsWith(".ec", Qt::CaseInsensitive))) {
            QMap<Str, Library> loaded;
            for (auto &d : local.items)
                if (d.kind == DependencyKind::Library && !sourceReference(d) && d.owner.isEmpty() &&
                    !d.missing())
                    loaded[d.name] = d.library;
            auto original = decodeLegacy(readFile(path), libraryPath(path), nullptr, loaded, draft.root);
            original.root = draft.root;
            original.index["名称"] = draft.index["名称"];
            for (auto key : {"模块", "源码支持库", "依赖位置"})
                if (draft.index.contains(key))
                    original.index[key] = draft.index[key];
            for (auto &file : draft.paths("支持库")) {
                if (original.files.contains(file))
                    original.files[file] = draft.files[file];
                else
                    original.add("支持库", file, draft.files[file]);
            }
            setProject(std::move(original), path);
        } else
            project = std::move(draft);
        dirty();
    }
    fillLibrary();
    refreshIndex();
    showInfo(dependencies.summary());
    return dependencies.problems().isEmpty();
}
} // namespace e::ide
