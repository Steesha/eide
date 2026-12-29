#include "workbench.hpp"

namespace e::ide {
namespace {
Str choose(QWidget *parent,bool module,Str folder,const Str &name={}) {
    auto title=module?"选择易模块":"选择支持库";
    auto filter=module?"易模块 (*.ec *.EC)":"易语言支持库 (*.fne *.FNE *.npk *.NPK)";
    if(!name.isEmpty()) folder=QDir(folder).filePath(name);
    return QFileDialog::getOpenFileName(parent,title,folder,filter);
}
Str folder(const Project &p,bool module) {
    auto lib=libraryPath(QDir(p.root).absoluteFilePath("工程.eproj"));
    if(lib.isEmpty()) return p.root;
    auto path=module?QDir(lib).absoluteFilePath("../ecom"):lib;
    return QDir(path).exists()?path:p.root;
}
}
void Workbench::refreshPlatforms() {
    auto enabled=dependencies.nativeTargets();
    auto missing=dependencies.problems();
    Str text;
    if(!missing.isEmpty()) text=Str("缺少 %1 项依赖    Alt+L").arg(missing.size());
    else if(enabled.isEmpty()) text=dependencies.targets.isEmpty()?"依赖没有共同目标平台":"缺少 64 位原生实现    Alt+L";
    else if(enabled.size()==allPlatforms().size()) text="原生目标    "+enabled.join(" / ");
    else text="仅支持    "+enabled.join(" / ");
    platforms->setText(text+"    本机    "+hostPlatform()+"    ");
    platforms->setStyleSheet(!missing.isEmpty() || !enabled.contains(hostPlatform())?"color:#990000;":"");
    auto info=dependencies.summary();
    platforms->setToolTip(info.left(1600).toHtmlEscaped().replace("\n","<br>"));
    if(!missing.isEmpty() || !enabled.contains(hostPlatform())) hint->setPlainText(info);
}
void Workbench::addLibrary() {
    auto file=choose(this,false,folder(project,false));
    if(file.isEmpty()) return;
    sync();Dependencies::addLibrary(project,file);
    dirty();fillLibrary();refreshIndex();left->setCurrentIndex(0);
    showInfo(dependencies.summary());
}
void Workbench::addModule() {
    auto file=choose(this,true,folder(project,true));
    if(file.isEmpty()) return;
    sync();Dependencies::addModule(project,file);
    dirty();fillLibrary();refreshIndex();left->setCurrentIndex(0);
    if(!dependencies.problems().isEmpty()) manageDependencies(true);
    showInfo(dependencies.summary());
}
bool Workbench::manageDependencies(bool missingOnly,const Str &moduleKey) {
    sync();
    Project draft=project;
    auto deps=Dependencies::inspect(draft);
    if(missingOnly && deps.problems().isEmpty()) return true;
    QDialog dialog(this);
    dialog.setObjectName("dependencies");
    dialog.setWindowTitle(missingOnly?"请指定支持库或易模块的位置":"支持库和易模块配置");
    dialog.resize(750,418);
    auto layout=new QVBoxLayout(&dialog);
    auto message=new QLabel;
    message->setWordWrap(true);layout->addWidget(message);
    auto table=new QTreeWidget;
    table->setObjectName("references");
    table->setHeaderLabels({"名称","类型","目标平台","文件位置或说明"});
    table->setColumnWidth(0,178);table->setColumnWidth(1,76);table->setColumnWidth(2,161);
    table->setRootIsDecorated(false);table->setUniformRowHeights(true);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setStyleSheet("QTreeWidget::item {height:20px;}");
    layout->addWidget(table,1);
    auto detail=new QPlainTextEdit;
    detail->setObjectName("dependencyDetails");
    detail->setReadOnly(true);detail->setMaximumHeight(85);
    detail->setTabChangesFocus(true);layout->addWidget(detail);
    auto bar=new QHBoxLayout;layout->addLayout(bar);
    auto button=[&](Str label,Str name) {
        auto b=new QPushButton(label);b->setObjectName(name);b->setAutoDefault(false);
        bar->addWidget(b);return b;
    };
    auto browse=button("定位文件(&L)...","locate");
    auto addNative=button("内置支持库","addNativeLibrary");
    auto native=new QMenu(addNative);
    addNative->setMenu(native);
    auto addLib=button("选择支持库...","addLibrary");
    auto addModule=button("添加易模块...","addModule");
    auto remove=button("移除引用","removeDependency");
    bar->addStretch();
    auto ok=button("确定","acceptDependencies");ok->setDefault(true);
    auto cancel=button("取消","cancelDependencies");
    connect(ok,&QPushButton::clicked,&dialog,&QDialog::accept);
    connect(cancel,&QPushButton::clicked,&dialog,&QDialog::reject);
    auto selected=[&] {
        return table->currentItem()?table->currentItem()->data(0,Qt::UserRole).toInt():-1;
    };
    auto change=[&] {
        int i=selected();
        bool valid=i>=0 && i<deps.items.size();
        auto d=valid?deps.items[i]:Dependency{};
        browse->setEnabled(valid && !d.builtin && d.kind!=DependencyKind::External &&
                           (d.kind==DependencyKind::Library || !d.key.isEmpty()));
        bool canRemove=valid && d.owner.isEmpty() && !d.key.isEmpty() && d.kind!=DependencyKind::External &&
                       !draft.index.contains("原格式") && d.name.compare("krnln",Qt::CaseInsensitive);
        remove->setEnabled(canRemove);
        remove->setToolTip(canRemove?"保留文件，仅移除工程中的引用":"旧格式的引用包含固定编号，导出时需要保留");
        QStringList lines;
        if(!d.problem.isEmpty()) lines<<d.problem;
        if(!d.nativeIssue.isEmpty()) lines<<d.nativeIssue;
        lines<<d.restrictions;
        if(!d.description.isEmpty()) lines<<d.description;
        if(!d.owner.isEmpty()) lines<<"引用位置    "+d.owner;
        if(!d.requested.isEmpty()) lines<<"所需文件    "+d.requested;
        if(!d.path.isEmpty()) lines<<QDir::toNativeSeparators(d.path);
        if(d.kind==DependencyKind::External) lines<<d.key;
        if(d.name.endsWith(".npk",Qt::CaseInsensitive)) lines<<"COM 包装库需要 Windows 和已安装的 COM 组件。";
        else if(d.kind==DependencyKind::Library && !d.builtin)
            lines<<"原版 FNE 使用 Windows x86 接口。识别命令表可用于编辑，运行还需要目标平台的实现。";
        detail->setPlainText(lines.join("\n"));
    };
    auto refresh=[&] {
        table->clear();
        int firstMissing=-1,requested=-1;
        auto errors=deps.problems();
        int row=0;
        for(int i=0;i<deps.items.size();++i) {
            auto &d=deps.items[i];
            if(!d.owner.isEmpty() && d.builtin && d.nativeIssue.isEmpty() && d.restrictions.isEmpty()) continue;
            if(!moduleKey.isEmpty() && d.kind==DependencyKind::Module && d.owner.isEmpty() && d.key==moduleKey)
                requested=row;
            auto location=d.implementation();
            auto item=new QTreeWidgetItem(table,{d.name,d.label(),d.platforms.join("、"),location});
            item->setData(0,Qt::UserRole,i);item->setToolTip(3,location);
            item->setIcon(0,art().strip(146,d.kind==DependencyKind::Library?0:d.kind==DependencyKind::Module?2:3));
            if(d.missing()) {
                item->setForeground(0,Qt::darkRed);item->setForeground(3,Qt::darkRed);
                if(firstMissing<0) firstMissing=row;
            }
            if(!d.platforms.contains(hostPlatform())) item->setForeground(2,Qt::darkRed);
            if(!d.nativeIssue.isEmpty()) item->setForeground(3,Qt::darkRed);
            ++row;
        }
        table->setCurrentItem(table->topLevelItem(requested>=0?requested:qMax(0,firstMissing)));
        auto targets=deps.nativeTargets();
        auto info=Str("本机    ")+hostPlatform()+"      64 位原生目标    "+(targets.isEmpty()?"暂无":targets.join("、"));
        if(!errors.isEmpty()) info+=Str("\n有 %1 项依赖尚未定位。双击红色项目选择文件，也可以先编辑源码。").arg(errors.size());
        else if(targets.isEmpty() && !deps.targets.isEmpty()) info+="\n可继续编辑和补全。编译前需要移植下方标出的支持库或组件。";
        else info+=deps.legacyErrors.isEmpty()?"\n原版易语言只能在 Windows 上编译导出的 .e、.ec。":"\n"+deps.legacyErrors.first();
        message->setText(info);
        ok->setText(errors.isEmpty()?"确定":"继续编辑");
        change();
    };
    auto apply=[&](const std::function<void(Project &)> &fn) {
        try {
            auto next=draft;
            fn(next);
            auto resolved=Dependencies::inspect(next);
            table->clear();draft=std::move(next);deps=std::move(resolved);
            refresh();
        } catch(const Error &e) {QMessageBox::warning(&dialog,"依赖配置",e.message);}
    };
    connect(native,&QMenu::aboutToShow,&dialog,[&]{
        native->clear();
        for(auto &name:nativeLibraryNames()) {
            auto lib=nativeLibrary(name);
            if(lib.name.isEmpty()) continue;
            auto action=native->addAction(lib.caption+"    "+name);
            for(const auto &d:deps.items)
                if(d.owner.isEmpty() && d.kind==DependencyKind::Library && !d.name.compare(name,Qt::CaseInsensitive))
                    action->setEnabled(false);
            connect(action,&QAction::triggered,&dialog,[&,name]{
                apply([&](Project &next){Dependencies::addNativeLibrary(next,name);});
            });
        }
    });
    auto locate=[&] {
        int i=selected();
        if(i<0 || !browse->isEnabled()) return;
        auto d=deps.items.at(i);
        bool module=d.kind==DependencyKind::Module;
        auto name=QFileInfo(d.requested).fileName();
        if(name.isEmpty()) name=d.name+(module?".ec":d.name.endsWith(".npk",Qt::CaseInsensitive)?"":".fne");
        auto file=choose(&dialog,module,folder(draft,module),name);
        if(!file.isEmpty()) apply([&](Project &next){deps.locate(next,i,file);});
    };
    connect(table,&QTreeWidget::currentItemChanged,&dialog,change);
    connect(browse,&QPushButton::clicked,&dialog,locate);
    connect(table,&QTreeWidget::itemDoubleClicked,&dialog,locate);
    connect(addLib,&QPushButton::clicked,&dialog,[&] {
        auto file=choose(&dialog,false,folder(draft,false));
        if(!file.isEmpty()) apply([&](Project &next){Dependencies::addLibrary(next,file);});
    });
    connect(addModule,&QPushButton::clicked,&dialog,[&] {
        auto file=choose(&dialog,true,folder(draft,true));
        if(!file.isEmpty()) apply([&](Project &next){Dependencies::addModule(next,file);});
    });
    connect(remove,&QPushButton::clicked,&dialog,[&] {
        if(!remove->isEnabled() || selected()<0) return;
        auto d=deps.items.at(selected());
        apply([&](Project &next){
            if(d.kind==DependencyKind::Module) {
                auto list=next.index.value("模块").toArray();list.removeAt(d.key.toInt());next.index["模块"]=list;
            } else {
                auto paths=next.paths("支持库");paths.removeAll(d.key);next.files.remove(d.key);
                next.index["支持库"]=List::fromStringList(paths);
            }
        });
    });
    refresh();
    if(!dialog.exec()) return false;
    if(draft.index!=project.index || draft.files!=project.files) {
        // The unreconciled source of an imported file can contain numeric
        // placeholders. Re-decode it only while no user edits would be lost.
        if(!modified && (path.endsWith(".e",Qt::CaseInsensitive) || path.endsWith(".ec",Qt::CaseInsensitive))) {
            QMap<Str,Library> loaded;
            for(auto &d:deps.items)
                if(d.kind==DependencyKind::Library && d.owner.isEmpty() && !d.missing()) loaded[d.name]=d.library;
            auto original=decodeLegacy(readFile(path),libraryPath(path),nullptr,loaded);
            original.root=draft.root;
            original.index["名称"]=draft.index["名称"];
            for(auto key:{"模块","依赖位置"}) if(draft.index.contains(key)) original.index[key]=draft.index[key];
            for(auto &file:draft.paths("支持库")) {
                if(original.files.contains(file)) original.files[file]=draft.files[file];
                else original.add("支持库",file,draft.files[file]);
            }
            setProject(std::move(original),path);
        } else project=std::move(draft);
        dirty();
    }
    fillLibrary();refreshIndex();
    showInfo(dependencies.summary());
    return dependencies.problems().isEmpty();
}
} // namespace e
