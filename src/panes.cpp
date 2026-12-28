#include "workbench.hpp"

namespace e::ide {
namespace {
QTreeWidgetItem *node(QTreeWidgetItem *parent,const Str &label,int icon,const Str &path={},int line=0) {
    auto child=new QTreeWidgetItem(parent,{label});
    child->setData(0,Qt::UserRole,path);
    child->setData(0,Qt::UserRole+1,line);
    child->setIcon(0,art().strip(231,icon));
    return child;
}
QTreeWidget *tree() {
    auto t=new QTreeWidget;
    t->setHeaderHidden(true);
    t->setIndentation(17);
    t->setIconSize({16,16});
    t->setUniformRowHeights(true);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    t->setTextElideMode(Qt::ElideNone);
    t->header()->setStretchLastSection(false);
    t->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->setStyleSheet("QTreeWidget::item {height: 18px; padding-right: 3px;}");
    return t;
}
QVBoxLayout *dock(QWidget *pane,QAction *action,bool grip=true) {
    auto layout=new QVBoxLayout(pane);
    layout->setContentsMargins(1,1,1,1);
    layout->setSpacing(1);
    if(grip) {
        auto top=new QHBoxLayout;top->setSpacing(2);
        auto lines=new QVBoxLayout;lines->setSpacing(1);
        for(int i=0;i<2;++i) {
            auto line=new QFrame;
            line->setFrameStyle(QFrame::HLine|QFrame::Raised);
            line->setFixedHeight(3);lines->addWidget(line);
        }
        top->addLayout(lines);
        auto close=new QToolButton;
        close->setAutoRaise(true);close->setFixedSize(15,14);
        close->setText("×");close->setToolTip("隐藏");
        QObject::connect(close,&QToolButton::clicked,action,&QAction::trigger);
        top->addWidget(close);
        layout->addLayout(top);
    }
    return layout;
}
const auto baseKeys=Str("名称 备注 左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针").split(' ');
const auto boolKeys=Str("可视 禁止 选中 允许选择多项 自动排序 单选 多列 是否允许多行 隐藏选择 控制按钮 最大化按钮 最小化按钮 总在最前 可否移动").split(' ');
const auto numericKeys=Str("左边 顶边 宽度 高度 时钟周期 位置 最小位置 最大位置 现行选中项 现行子夹 类型值 最大文本长度 最大允许长度 行间距").split(' ');
}
void Workbench::createPanes() {
    auto all=new QSplitter(Qt::Vertical);
    auto upper=new QSplitter(Qt::Horizontal);
    all->setChildrenCollapsible(false);upper->setChildrenCollapsible(false);
    all->setHandleWidth(4);upper->setHandleWidth(4);
    setCentralWidget(all);all->addWidget(upper);
    leftPane=new QWidget;upper->addWidget(leftPane);
    auto layout=dock(leftPane,showLeft);
    left=new QTabWidget;
    left->setObjectName("workspace");
    left->setTabPosition(QTabWidget::South);
    left->setIconSize({16,16});
    left->tabBar()->setStyleSheet("QTabBar::tab {padding: 3px 6px 4px;}");
    layout->addWidget(left);
    libraries=tree();program=tree();
    libraries->setObjectName("libraryTree");program->setObjectName("projectTree");
    left->addTab(libraries,art().strip(146,0),"支持库");
    left->addTab(program,art().strip(146,1),"程序");
    setupProperties();
    connect(program,&QTreeWidget::itemActivated,this,[this](QTreeWidgetItem *item,int){
        guarded([&]{
            if(item->data(0,Qt::UserRole+4).toBool()) {manageDependencies();return;}
            activate(item->data(0,Qt::UserRole).toString(),item->data(0,Qt::UserRole+1).toInt());
            auto index=item->data(0,Qt::UserRole+3);
            if(index.isValid() && designer()) designer()->select(index.toInt());
        });
    });
    connect(libraries,&QTreeWidget::currentItemChanged,this,[this](QTreeWidgetItem *item,QTreeWidgetItem*){
        if(!item) return;
        auto doc=item->data(0,Qt::UserRole).toString();
        if(!doc.isEmpty()) showInfo(item->text(0)+"\n"+doc);
    });
    connect(libraries,&QTreeWidget::itemActivated,this,[this](QTreeWidgetItem *item,int){
        auto insert=item->data(0,Qt::UserRole+2).toString();
        if(!insert.isEmpty() && editor()) editor()->insertText(insert);
    });
    docs=new QTabWidget;
    docs->setObjectName("documents");
    docs->setTabPosition(QTabWidget::South);
    docs->setTabShape(QTabWidget::Triangular);
    docs->setMovable(true);
    docs->setIconSize({16,16});
    upper->addWidget(docs);
    connect(docs,&QTabWidget::currentChanged,this,[this](int){activePage();});
    connect(docs,&QTabWidget::tabBarDoubleClicked,this,[this](int i){removePage(i);});
    palettePane=new QWidget;
    palettePane->setObjectName("palette");
    upper->addWidget(palettePane);
    setupPalette(dock(palettePane,showPalette));
    outputPane=new QWidget;
    all->addWidget(outputPane);
    auto console=dock(outputPane,showBottom,false);
    bottom=new QTabWidget;
    bottom->setObjectName("output");
    bottom->setIconSize({16,16});
    console->addWidget(bottom);
    QStringList tabs{"提示","输出","调用表","监视表","变量表","搜寻1","搜寻2","剪辑历史"};
    for(int i=0;i<tabs.size();++i) {
        auto field=new QPlainTextEdit;
        field->setReadOnly(true);
        field->setObjectName(tabs[i]);
        field->setLineWrapMode(QPlainTextEdit::NoWrap);
        field->setMaximumBlockCount(30000);
        field->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        field->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        bottom->addTab(field,art().strip(148,i),tabs[i]);
        if(i==0) hint=field;
        if(i==1) log=field;
        if(i==5) searchResult=field;
    }
    auto close=new QToolButton;
    close->setText("×");close->setFixedSize(17,16);
    close->setAutoRaise(true);close->setToolTip("隐藏输出夹");
    connect(close,&QToolButton::clicked,showBottom,&QAction::trigger);
    bottom->setCornerWidget(close);
    upper->setStretchFactor(0,0);
    upper->setStretchFactor(1,1);
    upper->setStretchFactor(2,0);
    all->setStretchFactor(0,1);all->setStretchFactor(1,0);
    upper->setSizes({228,880,132});
    all->setSizes({510,178});
}
void Workbench::setupPalette(QVBoxLayout *layout) {
    auto header=new QLabel("基本组件");
    header->setFrameStyle(QFrame::Panel|QFrame::Raised);
    header->setAlignment(Qt::AlignCenter);
    header->setFixedHeight(22);
    layout->addWidget(header);
    auto area=new QScrollArea;
    auto grid=new QWidget;
    auto buttons=new QGridLayout(grid);
    buttons->setSpacing(1);
    buttons->setContentsMargins(2,2,2,2);
    buttons->setAlignment(Qt::AlignLeft|Qt::AlignTop);
    tools=new QButtonGroup(this);
    auto names=Str("指针 编辑框 图片框 外形框 画板 分组框 标签 按钮 选择框 单选框 组合框 列表框 选择列表框 横向滚动条 纵向滚动条 进度条 滑块条 选择夹 影像框 日期框 月历 驱动器框 目录框 文件框 颜色选择器 超级链接框 调节器 通用对话框 时钟 打印机 数据报 客户 服务器 端口 表格 数据源 通用提供者 图形按钮 外部数据库 数据库提供者").split(' ');
    for(int i=0;i<names.size();++i) {
        auto b=new QToolButton;
        b->setObjectName("tool_"+names[i]);
        b->setAccessibleName(names[i]);b->setToolTip(names[i]);
        b->setIcon(art().widget(names[i]));b->setIconSize({24,24});b->setFixedSize(29,29);
        b->setAutoRaise(true);b->setCheckable(true);b->setChecked(i==0);
        tools->addButton(b,i);
        buttons->addWidget(b,i/4,i%4);
        connect(b,&QToolButton::clicked,this,[this,b]{
            if(designer()) designer()->setTool(b->toolTip());
            showInfo(b->toolTip());
        });
    }
    grid->setMinimumSize(buttons->minimumSize());
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(grid);
    area->setWidgetResizable(true);
    area->setAlignment(Qt::AlignHCenter);
    layout->addWidget(area);
    palettePane->setMinimumWidth(127);
}
void Workbench::setupProperties() {
    auto panel=new QWidget;
    auto wrap=new QVBoxLayout(panel);
    wrap->setSpacing(2);wrap->setContentsMargins(1,1,1,1);
    objects=new QComboBox;events=new QComboBox;
    objects->setObjectName("componentSelector");events->setObjectName("eventSelector");
    props=new QTableWidget(0,2);
    props->setObjectName("propertyGrid");
    props->horizontalHeader()->hide();props->verticalHeader()->hide();
    props->setColumnWidth(0,87);
    props->verticalHeader()->setMinimumSectionSize(17);
    props->verticalHeader()->setDefaultSectionSize(19);
    props->horizontalHeader()->setStretchLastSection(true);
    props->setSelectionMode(QAbstractItemView::SingleSelection);
    props->setEditTriggers(QAbstractItemView::AllEditTriggers);
    props->setGridStyle(Qt::SolidLine);
    props->setStyleSheet("QTableView {gridline-color: #b0b0b0;}");
    wrap->addWidget(objects);wrap->addWidget(props);wrap->addWidget(events);
    left->addTab(panel,art().strip(146,2),"属性");
    connect(objects,qOverload<int>(&QComboBox::activated),this,[this](int i){
        if(auto d=designer()) d->select(i-1);
    });
    connect(events,qOverload<int>(&QComboBox::activated),this,[this](int i){
        if(i>0) guarded([&]{goToEvent(events->itemText(i));});
    });
    connect(props,&QTableWidget::cellChanged,this,[this](int row,int col){
        auto d=designer();
        if(!d || col!=1 || !props->item(row,0)) return;
        auto key=props->item(row,0)->text();
        auto text=props->item(row,col)->text();
        guarded([&]{
            QJsonValue v=text;
            if(numericKeys.contains(key)) {
                bool ok=false;
                v=text.toInt(&ok);
                require(ok,"请输入整数");
            } else if(boolKeys.contains(key)) {
                require(QStringList{"真","假","1","0"}.contains(text),"请输入真或假");
                v=(text=="真" || text=="1");
            }
            d->setPropertyValue(key,v);
        });
        QTimer::singleShot(0,this,[this]{refreshProps();});
    });
}
void Workbench::refreshProps() {
    auto d=designer();
    if(!d || props->property("updating").toBool()) return;
    props->setProperty("updating",true);
    QSignalBlocker block(props);
    auto c=d->selected();
    int row=props->currentRow(),pos=props->verticalScrollBar()->value();
    auto type=c["类型"].toString("窗口");
    objects->clear();events->clear();
    objects->addItem(d->data()["名称"].toString()+"  窗口");
    for(auto item:d->data()["组件"].toArray()) {
        auto w=item.toObject();
        objects->addItem(w["名称"].toString()+"  "+w["类型"].toString());
    }
    objects->setCurrentIndex(d->selectedIndex()+1);
    procedures->setCurrentIndex(d->selectedIndex()+1);
    Library lib;
    for(const auto &dep:dependencies.items) if(dep.library.types.contains(type)) {lib=dep.library;break;}
    auto index=lib.types.indexOf(type)+1;
    auto keys=baseKeys;
    for(auto k:lib.props.value(index)) {
        if(k=="类型" && type=="组合框") k="类型值";
        if(!k.isEmpty() && k!="类型" && !keys.contains(k)) keys<<k;
    }
    for(auto k:{"列表项目","页标题"}) if(c.contains(k) && !keys.contains(k)) keys<<k;
    for(auto k:{"标题","内容","时钟周期"}) if(c.contains(k) && !keys.contains(k)) keys<<k;
    props->setRowCount(0);props->setRowCount(keys.size());
    for(int i=0;i<keys.size();++i) {
        auto caption=new QTableWidgetItem(keys[i]);
        caption->setFlags(Qt::ItemIsEnabled);
        caption->setForeground(QColor("#002f89"));
        caption->setBackground(QColor("#d4e4ec"));
        props->setItem(i,0,caption);
        auto v=c[keys[i]];
        if(keys[i]=="列表项目" || keys[i]=="页标题") {
            auto button=new QPushButton(Str("(%1 项) ...").arg(v.toArray().size()));
            button->setObjectName("edit_"+keys[i]);
            auto key=keys[i];
            connect(button,&QPushButton::clicked,this,[this,key]{
                auto d=designer();
                if(!d) return;
                QStringList lines;
                for(auto item:d->selected()[key].toArray()) lines<<item.toString();
                QDialog dialog(this);
                dialog.setWindowTitle("编辑"+key);
                dialog.resize(364,300);
                auto layout=new QVBoxLayout(&dialog);
                layout->addWidget(new QLabel("每行输入一个"+Str(key=="页标题"?"子夹标题":"项目")));
                auto edit=new QPlainTextEdit(lines.join('\n'));
                edit->setObjectName("listEditor");
                edit->setLineWrapMode(QPlainTextEdit::NoWrap);
                layout->addWidget(edit,1);
                auto buttons=new QDialogButtonBox;
                auto accept=buttons->addButton("确定",QDialogButtonBox::AcceptRole);
                accept->setDefault(true);
                buttons->addButton("取消",QDialogButtonBox::RejectRole);
                layout->addWidget(buttons);
                connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
                connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
                edit->setFocus();
                if(!dialog.exec()) return;
                guarded([&]{
                    Str contents=edit->toPlainText();
                    auto list=contents.isEmpty()?QStringList{}:contents.split('\n');
                    require(list.size()<=65535,"项目过多");
                    require(key!="页标题" || !list.isEmpty(),"选择夹至少需要一页");
                    d->setPropertyValue(key,List::fromStringList(list));
                });
            });
            props->setCellWidget(i,1,button);
            continue;
        }
        Str value=v.toVariant().toString();
        if(boolKeys.contains(keys[i])) value=v.toBool(keys[i]=="可视" || keys[i]=="控制按钮" || keys[i]=="可否移动")?"真":"假";
        auto item=new QTableWidgetItem(value);
        if(v.isArray() || v.isObject() || (!c.contains(keys[i]) && !baseKeys.contains(keys[i]) && !boolKeys.contains(keys[i]) &&
            !numericKeys.contains(keys[i]) && !QStringList{"内容","标题","图片"}.contains(keys[i]))) {
            item->setFlags(item->flags()&~Qt::ItemIsEditable);
            item->setToolTip("此属性暂未提供编辑");
            item->setBackground(QColor("#f1f1f1"));
        }
        props->setItem(i,1,item);
    }
    if(row>=0 && row<keys.size()) props->setCurrentCell(row,0);
    props->verticalScrollBar()->setValue(pos);
    auto names=lib.eventNames(index);
    if(!names.contains(Library::primaryEvent(type))) names.prepend(Library::primaryEvent(type));
    names.removeAll("");names.removeDuplicates();
    events->addItem("选择要编辑的事件…");events->addItems(names);
    props->setProperty("updating",false);
}

void Workbench::fillLibrary() {
    libraries->clear();
    QVector<Library> sdk;
    try {
        dependencies=Dependencies::inspect(project);
        refreshPlatforms();
    } catch(const Error &x) {
        dependencies=Dependencies{};
        platforms->setText("依赖声明需要修正");
        platforms->setToolTip(x.message);
        Dependency builtin;builtin.library=Library::load(libraryPath(path),"krnln");dependencies.items<<builtin;
    }
    for(auto &dependency:dependencies.items) {
        if(dependency.kind!=DependencyKind::Library || !dependency.owner.isEmpty()) continue;
        auto lib=dependency.library;
        sdk<<lib;
        auto label=dependency.description;
        if(label.isEmpty()) label=lib.caption.isEmpty()?lib.name:lib.caption;
        auto root=node(libraries->invisibleRootItem(),label,0);
        if(sdk.size()==1) root->setExpanded(true);
        if(dependency.missing()) {
            root->setText(0,label+" （未定位）");root->setForeground(0,Qt::darkRed);
            root->setToolTip(0,dependency.problem);
        }
        QVector<QTreeWidgetItem*> groups;
        for(auto name:lib.categories) {
            name.remove(QRegularExpression("^[0-9]{4}"));
            groups<<node(root,name,2);
        }
        if(groups.isEmpty()) groups<<node(root,"命令",2);
        auto cmd=[&](QTreeWidgetItem *parent,int i) {
            auto s=lib.commands.value(i);
            if(s.isEmpty()) return;
            auto child=node(parent,s,3,lib.help.value(i));
            Str text=s+" ()";
            static const QMap<Str,Str> pairs{{"如果","否则\n\n.如果结束"},{"如果真","如果真结束"},
                {"判断","默认\n\n.判断结束"},{"计次循环首","计次循环尾 ()"},{"变量循环首","变量循环尾 ()"},
                {"判断循环首","判断循环尾 ()"},{"循环判断首","循环判断尾 ()"}};
            if(pairs.contains(s)) text="."+(s=="判断"?"判断开始":s)+Str(" ()\n\n.")+pairs[s];
            child->setData(0,Qt::UserRole+2,text);
        };
        for(int i=0;i<lib.commands.size();++i) {
            auto group=lib.group.value(i,1);
            if(group>0 && group<=groups.size()) cmd(groups[group-1],i);
        }
        auto types=node(root,"数据类型",4);
        for(int i=0;i<lib.types.size();++i) {
            auto type=lib.types[i];
            if(type.isEmpty()) continue;
            auto t=node(types,type,5);
            for(auto index:lib.members.value(i+1)) cmd(t,index);
            for(auto &field:lib.props.value(i+1)) if(!field.isEmpty()) node(t,field,6);
        }
        QMap<Str,QTreeWidgetItem*> wrapped;
        for(auto &item:lib.completions) {
            if(item.owner.isEmpty()) wrapped[item.name]=node(types,item.name,5,item.help);
            else node(wrapped.value(item.owner,types),item.name,6,item.help);
        }
        auto constants=node(root,"常量",7);
        for(auto &c:lib.constants) if(!c.isEmpty()) node(constants,c,8)->setData(0,Qt::UserRole+2,"#"+c);
    }
    symbols.reset(project,sdk);
    for(auto &m:dependencies.modules) {
        auto name=QFileInfo(m.path).fileName();
        auto root=node(libraries->invisibleRootItem(),name,0,m.path);
        symbols.addModule(m.project,name);
        for(auto &u:Source::parse(m.project).units)
            for(auto &proc:u.methods) if(proc.head.fields.value(2).contains("公开")) {
                QStringList args;
                for(auto &arg:proc.params) args<<arg.name()+" "+arg.fields.value(1);
                auto doc=proc.name()+" ("+args.join(", ")+")  "+proc.head.fields.value(1)+"\n"+proc.head.fields.value(3);
                auto item=node(root,proc.name(),3,doc);
                item->setData(0,Qt::UserRole+2,proc.name()+" ()");
            }
    }
}
void Workbench::refreshIndex() {
    symbols.updateForms(project);
    for(auto it=editors.cbegin();it!=editors.cend();++it) symbols.update(it.key(),it.value()->source());
    QSet<Str> expanded;
    for(QTreeWidgetItemIterator it(program);*it;++it) if((*it)->isExpanded()) expanded.insert((*it)->text(0));
    program->clear();
    files->clear();
    auto root=program->invisibleRootItem();
    auto units=node(root,"程序集",0);
    auto windows=node(root,"窗口",1);
    auto classes=node(root,"类模块",2);
    auto tables=node(root,"程序数据",4);
    auto assets=node(root,"资源表",8);
    auto libs=node(root,"支持库",0);
    if(!project.index.value("模块").toArray().isEmpty()) {
        auto modules=node(root,"模块引用表",0);
        for(auto &d:dependencies.items) if(d.owner.isEmpty() && d.kind==DependencyKind::Module) {
            auto child=node(modules,d.name,d.missing()?8:2);
            child->setToolTip(0,d.missing()?d.problem:d.path);
            child->setData(0,Qt::UserRole+4,true);
            if(d.missing()) child->setForeground(0,Qt::darkRed);
        }
    }
    for(auto &f:project.paths("窗口")) {
        auto form=json(project.files[f]);
        auto name=form["名称"].toString();
        files->addItem(art().strip(146,2),name,f);
        auto w=node(windows,name,1,f);
        for(auto c:form["组件"].toArray()) {
            auto obj=c.toObject();
            auto leaf=node(w,obj["名称"].toString(),1,f);
            leaf->setIcon(0,art().widget(obj["类型"].toString()));
            leaf->setData(0,Qt::UserRole+3,w->childCount()-1);
        }
    }
    for(auto &f:project.editableSources()) {
        auto text=editors.contains(f)?editors[f]->source():utf8(project.files[f]);
        files->addItem(art().strip(146,1),display(f),f);
        QTreeWidgetItem *unit=nullptr;
        int n=0;
        auto lines=text.split('\n');
        for(auto &line:lines) {
            ++n;
            if(!line.contains('.') && !line.contains("．")) continue;
            try {
                auto l=splitLine(line,n,f);
                if(l.directive=="子程序") {
                    if(unit) node(unit,l.fields.value(0),3,f,n);
                } else if(l.directive=="类" || l.directive=="程序集") unit=node(l.directive=="类"?classes:units,l.fields.value(0),2,f,n);
            } catch(const Error &) {}
        }
        if(!unit) node(tables,display(f),6,f);
    }
    for(auto &f:project.paths("资源")) node(assets,QFileInfo(f).fileName(),7,f);
    for(auto &f:project.paths("支持库")) {
        auto lib=json(project.files[f]);
        node(libs,lib["说明"].toString(display(f)),0,f);
    }
    files->setCurrentIndex(files->findData(currentFile()));
    for(QTreeWidgetItemIterator it(program);*it;++it)
        if(expanded.contains((*it)->text(0)) || (*it)==units || (*it)==windows) (*it)->setExpanded(true);
    if(auto d=designer()) {
        procedures->clear();
        procedures->addItem(d->data()["名称"].toString(),-1);
        for(auto item:d->data()["组件"].toArray()) procedures->addItem(item.toObject()["名称"].toString(),procedures->count()-1);
        procedures->setCurrentIndex(d->selectedIndex()+1);
    } else if(editor()) {
        int line=editor()->textEdit()->textCursor().blockNumber()+1;
        procedures->clear();
        for(QTreeWidgetItemIterator it(program);*it;++it) {
            auto item=*it;
            if(item->data(0,Qt::UserRole)==currentFile() && item->parent() && item->parent()->parent()) {
                int pos=item->data(0,Qt::UserRole+1).toInt();
                procedures->addItem(item->text(0),pos);
                if(pos<=line) procedures->setCurrentIndex(procedures->count()-1);
            }
        }
    }
}
} // namespace e::ide
