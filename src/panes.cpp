#include "workbench.hpp"
#include "libs/drawing.hpp"
#include "libs/menu_design.hpp"
#include "libs/picture.hpp"
#include "libs/range.hpp"

namespace e::ide {
namespace {
QTreeWidgetItem *node(QTreeWidgetItem *parent, const Str &label, int icon, const Str &path = {},
                      int line = 0) {
    auto child = new QTreeWidgetItem(parent, {label});
    child->setData(0, Qt::UserRole, path);
    child->setData(0, Qt::UserRole + 1, line);
    child->setIcon(0, art().strip(231, icon));
    return child;
}
QTreeWidget *tree() {
    auto t = new QTreeWidget;
    t->setHeaderHidden(true);
    t->setIndentation(17);
    t->setIconSize({16, 16});
    t->setUniformRowHeights(true);
    t->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    t->setTextElideMode(Qt::ElideNone);
    t->header()->setStretchLastSection(false);
    t->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    t->setStyleSheet("QTreeWidget::item {height: 18px; padding-right: 3px;}");
    return t;
}
QVBoxLayout *dock(QWidget *pane, QAction *action, bool grip = true) {
    auto layout = new QVBoxLayout(pane);
    layout->setContentsMargins(1, 1, 1, 1);
    layout->setSpacing(1);
    if (grip) {
        auto top = new QHBoxLayout;
        top->setSpacing(2);
        auto lines = new QVBoxLayout;
        lines->setSpacing(1);
        for (int i = 0; i < 2; ++i) {
            auto line = new QFrame;
            line->setFrameStyle(QFrame::HLine | QFrame::Raised);
            line->setFixedHeight(3);
            lines->addWidget(line);
        }
        top->addLayout(lines);
        auto close = new QToolButton;
        close->setAutoRaise(true);
        close->setFixedSize(15, 14);
        close->setText("×");
        close->setToolTip("隐藏");
        QObject::connect(close, &QToolButton::clicked, action, &QAction::trigger);
        top->addWidget(close);
        layout->addLayout(top);
    }
    return layout;
}
const auto baseKeys = Str("名称 备注 左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针").split(' ');
QStringList boundColumns(Designer *d, const Str &source) {
    // No file inspection or connection is needed. Reuse columns already
    // bound in this form, plus known ordinals of an in-memory provider.
    if (source.isEmpty())
        return {};
    auto controls = d->data()["组件"].toArray();
    Str provider;
    QStringList names;
    for (auto entry : controls) {
        const auto item = entry.toObject();
        if (item["类型"] == "数据源" && item["名称"] == source)
            provider = item["数据提供者"].toString();
        if (item["数据源"] == source && item.contains("数据列"))
            names << item["数据列"].toVariant().toString();
    }
    QStringList columns;
    for (auto entry : controls) {
        const auto item = entry.toObject();
        if (item["类型"] != "通用提供者" || item["名称"] != provider)
            continue;
        for (int i = 1; i <= qMin(item["初始列数"].toInt(), 256); ++i)
            columns << Str::number(i);
    }
    columns << names;
    columns.removeAll("");
    columns.removeDuplicates();
    return columns;
}
QWidget *bindingEditor(Designer *d, const Json &object, const Str &key,
                       std::function<void(QJsonValue)> set) {
    const auto type = object["类型"].toString();
    const auto value = object[key];
    bool bound = type == "编辑框" || type == "标签" || type == "选择框" || type == "图片框" ||
                 type == "日期框" || type == "列表框" || type == "组合框";
    if (((bound || type == "表格") && key == "数据源") || (type == "数据源" && key == "数据提供者") ||
        (bound && key == "数据列")) {
        auto box = new QComboBox;
        auto text = value.toVariant().toString();
        box->setFrame(false);
        if (key == "数据列") {
            box->setEditable(true);
            box->setInsertPolicy(QComboBox::NoInsert);
            box->addItems(boundColumns(d, object["数据源"].toString()));
            box->setCurrentText(text);
            box->lineEdit()->setPlaceholderText("列名或列号");
            box->setToolTip("输入字段名称或从 1 开始的列号");
            QObject::connect(box->lineEdit(), &QLineEdit::editingFinished, box, [box, set, text] {
                if (box->currentText() != text)
                    set(box->currentText());
            });
        } else {
            box->addItem("（无）", QString());
            for (auto entry : d->data()["组件"].toArray()) {
                const auto item = entry.toObject();
                auto kind = item["类型"].toString();
                bool match = key == "数据源" ? kind == "数据源"
                                             : (kind == "通用提供者" || kind == "外部数据提供者" ||
                                                kind == "数据库提供者");
                if (match)
                    box->addItem(item["名称"].toString(), item["名称"].toString());
            }
            if (!text.isEmpty() && box->findData(text) < 0)
                box->addItem(text + "（未找到）", text);
            box->setCurrentIndex(text.isEmpty() ? 0 : box->findData(text));
            if (box->count() == 1)
                box->setToolTip("请先在当前窗口放置" + key + "组件");
        }
        QObject::connect(box, qOverload<int>(&QComboBox::activated), box, [box, set](int i) {
            set(box->isEditable() ? box->itemText(i) : box->itemData(i).toString());
        });
        return box;
    }
    if (type == "数据库提供者" && key == "数据库密码") {
        auto info = new QLabel("（不支持）");
        info->setToolTip("当前仅支持未加密的本地 WEDB 数据库。");
        return info;
    }
    if (type == "外部数据提供者" && key == "查询SQL") {
        auto edit = new QPushButton(value.toString().isEmpty() ? "输入查询…" : "编辑查询…");
        QObject::connect(edit, &QPushButton::clicked, edit, [edit, value, set] {
            QDialog dialog(edit->window());
            dialog.setWindowTitle("编辑查询 SQL");
            dialog.resize(480, 260);
            auto layout = new QVBoxLayout(&dialog);
            layout->addWidget(
                new QLabel("程序运行时调用刷新或添加才会执行一条只读查询。设计器不会连接数据库。"));
            auto entry = new QPlainTextEdit(value.toString());
            entry->setObjectName("dataSourceQuery");
            entry->setPlaceholderText("SELECT …");
            entry->setLineWrapMode(QPlainTextEdit::NoWrap);
            layout->addWidget(entry);
            auto buttons = new QDialogButtonBox;
            buttons->addButton("确定", QDialogButtonBox::AcceptRole);
            buttons->addButton("取消", QDialogButtonBox::RejectRole);
            QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            layout->addWidget(buttons);
            entry->setFocus();
            if (dialog.exec() == QDialog::Accepted && entry->toPlainText() != value.toString())
                set(entry->toPlainText());
        });
        return edit;
    }
    if ((type == "外部数据提供者" && key == "连接文本") ||
        (type == "数据库提供者" && key == "数据库文件名")) {
        auto entry = new QLineEdit(value.toString());
        entry->setFrame(false);
        if (key == "连接文本") {
            entry->setPlaceholderText("QSQLITE:路径");
            entry->setToolTip(
                "只读本地 SQLite，支持 :memory: 和 QSQLITE:本地路径。工程会保存此文本，请勿填入密码。");
            if (value.toString().contains('=') &&
                !value.toString().startsWith("QSQLITE:", Qt::CaseInsensitive))
                entry->setEchoMode(QLineEdit::Password);
        } else {
            entry->setPlaceholderText("本地 .edb 路径");
            entry->setToolTip("输入本地 WEDB 文件名。可使用相对于程序工作目录的路径。");
        }
        QObject::connect(entry, &QLineEdit::editingFinished, entry, [entry, set, value] {
            if (entry->text() != value.toString())
                set(entry->text());
        });
        return entry;
    }
    const bool sourceFlag = type == "数据源" && (key == "只读" || key == "允许添加" || key == "允许删除");
    const bool tableFlag = type == "表格" && QStringList{"允许选择块",   "显示标尺",     "显示空表格线",
                                                         "禁止调整行高", "禁止调整列宽", "允许粘贴扩展"}
                                                 .contains(key);
    const bool editFlag = type == "编辑框" && (key == "是否允许多行" || key == "隐藏选择");
    const bool rangeFlag = rt::range::supports(type) && (key == "允许选择" || key == "允许拖动跟踪");
    const bool toolbarFlag =
        type == "工具条" && (key == "平面" || key == "上边线" || key == "列表方式" || key == "允许多行");
    bool logical = sourceFlag || tableFlag || editFlag || rangeFlag || toolbarFlag ||
                   ((type == "标签" || type == "透明标签") && key == "是否自动折行") ||
                   (type == "状态条" && key == "尺寸调节器");
    QStringList options;
    if (logical)
        options << "假" << "真";
    else if (rt::range::supports(type)) {
        if (key == "方向")
            options << "横向" << "纵向";
        if (key == "显示方式")
            options << "分块" << "连续";
        if (key == "刻度类型")
            options << "无" << "上/左" << "下/右" << "双向";
        if (key == "边框")
            options << "无边框" << "凹入式" << "凸出式" << "浅凹入式" << "镜框式" << "单线边框式";
    } else if (type == "数据库提供者" && key == "字节集字段处理")
        options << "字节集" << "图片" << "文本";
    else if (type == "状态条" && key == "位置")
        options << "底边" << "顶边" << "自由";
    else if (type == "工具条" && key == "位置")
        options << "顶边" << "底边" << "自由";
    else if (type == "标签" || type == "透明标签") {
        if (key == "效果") {
            options << "通常" << "凹入" << "凸出" << "阴影";
            if (type == "标签")
                options << "透明";
        }
        if (key == "边框")
            options << "无边框" << "凹入式" << "凸出式" << "浅凹入式" << "镜框式" << "单线边框式"
                    << "渐变镜框式";
        if (key == "底图方式")
            options << "图片居左上" << "图片平铺" << "图片居中";
        if (key == "渐变背景方式")
            options << "无渐变背景" << "从上到下" << "从左到右" << "从左上到右下" << "从右上到左下"
                    << "从下到上" << "从右到左" << "从右下到左上" << "从左下到右上";
        if (key == "横向对齐方式")
            options << "左对齐" << "居中" << "右对齐";
        if (key == "纵向对齐方式")
            options << "顶对齐" << "居中" << "底对齐";
    } else if (type == "编辑框") {
        if (key == "输入方式")
            options = Str("通常 只读 密码 整数 小数 字节 短整数 整数型 长整数 小数型 双精度小数 日期时间")
                          .split(' ');
        if (key == "转换方式")
            options << "不转换" << "小写" << "大写";
        if (key == "调节器方式")
            options << "无调节器" << "自动调节器" << "手动调节器";
        if (key == "滚动条")
            options << "无" << "横向" << "纵向" << "横向和纵向";
        if (key == "对齐方式")
            options << "左对齐" << "居中" << "右对齐";
        if (key == "边框")
            options << "无边框" << "凹入式" << "凸出式" << "浅凹入式" << "镜框式" << "单线边框";
    }
    if (options.isEmpty())
        return nullptr;
    auto box = new QComboBox;
    box->setFrame(false);
    int index = logical ? int(value.toBool(key == "允许添加" || key == "允许删除" || key == "隐藏选择" ||
                                           key.startsWith("显示") || key.startsWith("允许") ||
                                           (toolbarFlag && key != "列表方式")))
                        : value.toInt(key == "边框" || key == "纵向对齐方式" ? 1 : 0);
    for (int n = 0; n < options.size(); ++n)
        box->addItem(logical ? options[n] : Str::number(n) + ". " + options[n], n);
    if (index < 0 || index >= box->count()) {
        box->addItem(Str::number(index), index);
        index = box->count() - 1;
    }
    box->setCurrentIndex(index);
    QObject::connect(box, qOverload<int>(&QComboBox::activated), box, [box, set, logical](int i) {
        auto n = box->itemData(i).toInt();
        set(logical ? QJsonValue(bool(n)) : QJsonValue(n));
    });
    return box;
}
const auto boolKeys =
    Str("接收文本 接收超文本 接收URL 接收文件 离线浏览 静默 多份打印方式 自动重画 播放动画 自动取透明色 旋转跟随 允许碰撞 是否自动折行 可视 禁止 选中 允许选择多项 自动排序 单选 多列 是否允许多行 隐藏选择 控制按钮 最大化按钮 最小化按钮 总在最前 可否移动 "
        "显示加减框 显示连线 显示根部线 允许编辑 始终显示选择项 是否有检查框 自动排列图标 标题自动换行 无表头 表头可单击 "
        "整行选择 显示表格线 表列可拖动 热点跟踪 手形指针 标注非热点 标注热点 平面滚动条 单一选择 平面 上边线 列表方式 允许多行 尺寸调节器 "
        "通常 存档 只读 系统 隐藏 创建时提示 文件必须存在 文件覆盖提示 目录必须存在 不改变目录 加粗 倾斜 删除线 下划线")
        .split(' ');
const auto numericKeys =
    Str("打印份数 最小页号 最大页号 首页页号 末页页号 打印选择区 左边空 顶边空 右边空 底边空 画板背景色 底图方式 绘画单位 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本背景颜色 显示方式 访问后的颜色 热点颜色 透明颜色 透明色 透明度 缩放比 动画间隔时间 动画自动销毁 趋向色 趋向程度 亮度 角度 生存时间 翻转 效果 渐变背景方式 渐变背景颜色1 渐变背景颜色2 渐变背景颜色3 横向对齐方式 纵向对齐方式 左边 顶边 宽度 高度 时钟周期 位置 最小位置 最大位置 现行选中项 现行子夹 类型值 最大文本长度 最大允许长度 行间距 "
        "起始选择位置 被选择字符数 输入方式 转换方式 调节器方式 调节器底限值 调节器上限值 滚动条 对齐方式 "
        "渐变边框宽度 渐变边框颜色1 渐变边框颜色2 渐变边框颜色3 "
        "图标对齐方式 排序方式 行高 检查框状态数 边框 起始空白 层次 快捷键 文本颜色 文本背景色 背景颜色 初始过滤器 字体颜色 字体大小 帮助命令 帮助标志值")
        .split(' ');
} // namespace
void Workbench::createPanes() {
    auto all = new QSplitter(Qt::Vertical);
    auto upper = new QSplitter(Qt::Horizontal);
    all->setChildrenCollapsible(false);
    upper->setChildrenCollapsible(false);
    all->setHandleWidth(4);
    upper->setHandleWidth(4);
    setCentralWidget(all);
    all->addWidget(upper);
    leftPane = new QWidget;
    upper->addWidget(leftPane);
    auto layout = dock(leftPane, showLeft);
    left = new QTabWidget;
    left->setObjectName("workspace");
    left->setTabPosition(QTabWidget::South);
    left->setIconSize({16, 16});
    left->tabBar()->setStyleSheet("QTabBar::tab {padding: 3px 6px 4px;}");
    layout->addWidget(left);
    libraries = tree();
    program = tree();
    program->setRootIsDecorated(false);
    program->setIndentation(18);
    libraries->setObjectName("libraryTree");
    program->setObjectName("projectTree");
    left->addTab(libraries, art().strip(146, 0), "支持库");
    left->addTab(program, art().strip(146, 1), "程序");
    setupProperties();
    connect(program, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        guarded([&] {
            if (item->data(0, Qt::UserRole + 4).toBool()) {
                manageDependencies(false, item->data(0, Qt::UserRole + 5).toString());
                return;
            }
            activate(item->data(0, Qt::UserRole).toString(), item->data(0, Qt::UserRole + 1).toInt());
            auto index = item->data(0, Qt::UserRole + 3);
            if (index.isValid() && designer())
                designer()->select(index.toInt());
        });
    });
    connect(libraries, &QTreeWidget::currentItemChanged, this,
            [this](QTreeWidgetItem *item, QTreeWidgetItem *) {
                if (!item)
                    return;
                auto doc = item->data(0, Qt::UserRole).toString();
                if (!doc.isEmpty())
                    showInfo(doc.startsWith(item->text(0) + " ") ? doc : item->text(0) + "\n" + doc);
            });
    libraries->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(libraries, &QTreeWidget::customContextMenuRequested, this, [this](QPoint point) {
        auto item = libraries->itemAt(point);
        if (!libraryCommands.contains(item))
            return;
        const auto symbol = libraryCommands.value(item);
        libraries->setCurrentItem(item);
        QMenu menu(this);
        auto jump = menu.addAction("查看实现\tCtrl+B");
        if (menu.exec(libraries->viewport()->mapToGlobal(point)) == jump)
            navigate(symbol);
    });
    connect(libraries, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item, int) {
        if ((QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::MetaModifier)) &&
            libraryCommands.contains(item))
            navigate(libraryCommands.value(item));
    });
    connect(libraries, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem *item, int) {
        if (libraryCommands.contains(item) && ((QApplication::keyboardModifiers() & Qt::ShiftModifier) ||
                                               (editor() && editor()->textEdit()->isReadOnly()))) {
            navigate(libraryCommands.value(item));
            return;
        }
        auto key = item->data(0, Qt::UserRole + 5).toString();
        if (!key.isEmpty()) {
            guarded([&] { manageDependencies(false, key); });
            return;
        }
        auto insert = item->data(0, Qt::UserRole + 2).toString();
        if (!insert.isEmpty() && editor())
            editor()->insertText(insert);
    });
    docs = new QTabWidget;
    docs->setObjectName("documents");
    docs->setTabPosition(QTabWidget::South);
    docs->setTabShape(QTabWidget::Triangular);
    docs->setMovable(true);
    docs->setIconSize({16, 16});
    upper->addWidget(docs);
    connect(docs, &QTabWidget::currentChanged, this, [this](int) { activePage(); });
    connect(docs, &QTabWidget::tabBarDoubleClicked, this, [this](int i) { removePage(i); });
    palettePane = new QWidget;
    palettePane->setObjectName("palette");
    upper->addWidget(palettePane);
    setupPalette(dock(palettePane, showPalette));
    outputPane = new QWidget;
    all->addWidget(outputPane);
    auto console = dock(outputPane, showBottom, false);
    bottom = new QTabWidget;
    bottom->setObjectName("output");
    bottom->setIconSize({16, 16});
    console->addWidget(bottom);
    QStringList tabs{"提示", "输出", "调用表", "监视表", "变量表", "搜寻1", "搜寻2", "剪辑历史"};
    for (int i = 0; i < 5; ++i) {
        if (i == 2) {
            createDebugPanes();
            i = 4;
            continue;
        }
        auto field = new QPlainTextEdit;
        field->setReadOnly(true);
        field->document()->setDocumentMargin(2);
        field->setObjectName(tabs[i]);
        field->setLineWrapMode(i ? QPlainTextEdit::NoWrap : QPlainTextEdit::WidgetWidth);
        field->setMaximumBlockCount(30000);
        field->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        field->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        bottom->addTab(field, art().strip(148, i), tabs[i]);
        if (i == 0)
            hint = field;
        if (i == 1)
            log = field;
    }
    setupSearchPages();
    auto close = new QToolButton;
    close->setText("×");
    close->setFixedSize(17, 16);
    close->setAutoRaise(true);
    close->setToolTip("隐藏输出夹");
    connect(close, &QToolButton::clicked, showBottom, &QAction::trigger);
    bottom->setCornerWidget(close);
    upper->setStretchFactor(0, 0);
    upper->setStretchFactor(1, 1);
    upper->setStretchFactor(2, 0);
    all->setStretchFactor(0, 1);
    all->setStretchFactor(1, 0);
    upper->setSizes({228, 880, 132});
    all->setSizes({510, 178});
}
void Workbench::setupPalette(QVBoxLayout *layout) {
    componentGroup = new QComboBox;
    componentGroup->setObjectName("componentGroup");
    componentGroup->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    componentGroup->setMinimumContentsLength(4);
    componentGroup->setFixedHeight(22);
    layout->addWidget(componentGroup);
    auto area = new QScrollArea;
    auto grid = new QWidget;
    toolGrid = new QGridLayout(grid);
    toolGrid->setSpacing(1);
    toolGrid->setContentsMargins(2, 2, 2, 2);
    toolGrid->setAlignment(Qt::AlignLeft | Qt::AlignTop);
    tools = new QButtonGroup(this);
    connect(componentGroup, qOverload<int>(&QComboBox::currentIndexChanged), this, &Workbench::showTools);
    refreshPalette({});
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(grid);
    area->setWidgetResizable(true);
    area->setAlignment(Qt::AlignHCenter);
    layout->addWidget(area);
    palettePane->setMinimumWidth(127);
}
void Workbench::refreshPalette(const QVector<Library> &libs) {
    QSignalBlocker block(componentGroup);
    auto current = componentGroup->currentText();
    componentGroup->clear();
    componentGroup->addItem(
        "基本组件",
        Str("指针 编辑框 图片框 外形框 画板 分组框 标签 按钮 选择框 单选框 组合框 列表框 选择列表框 横向滚动条 纵向滚动条 进度条 滑块条 选择夹 影像框 日期框 月历 驱动器框 目录框 文件框 颜色选择器 超级链接框 调节器 通用对话框 时钟 打印机 数据报 客户 服务器 端口 表格 数据源 通用提供者 图形按钮 外部数据库 数据库提供者 外部数据提供者")
            .split(' '));
    for (const auto &lib : libs) {
        if (!lib.name.compare("krnln", Qt::CaseInsensitive))
            continue;
        QStringList group{"指针"};
        for (int i = 0; i < lib.types.size(); ++i) {
            auto props = lib.props.value(i + 1);
            if (props.contains("左边") && props.contains("顶边") && !lib.types.at(i).isEmpty())
                group << lib.types[i];
        }
        if (group.size() > 1)
            componentGroup->addItem(lib.caption.isEmpty() ? lib.name : lib.caption, group);
    }
    componentGroup->setCurrentIndex(qMax(0, componentGroup->findText(current)));
    showTools(componentGroup->currentIndex());
}
void Workbench::showTools(int index) {
    if (index < 0)
        return;
    auto names = componentGroup->itemData(index).toStringList();
    while (auto item = toolGrid->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    if (auto d = designer())
        d->setTool({});
    for (int i = 0; i < names.size(); ++i) {
        auto b = new QToolButton;
        auto type = names.at(i);
        bool available = !i || nativeWidgets().contains(type);
        b->setObjectName("tool_" + type);
        b->setAccessibleName(type);
        b->setToolTip(type + (available ? "" : " （待移植）"));
        b->setIcon(art().widget(type));
        b->setIconSize({24, 24});
        b->setFixedSize(29, 29);
        b->setAutoRaise(true);
        b->setCheckable(true);
        b->setChecked(i == 0);
        tools->addButton(b, i);
        toolGrid->addWidget(b, i / 4, i % 4);
        connect(b, &QToolButton::clicked, this, [this, type, available] {
            if (designer())
                designer()->setTool(type);
            showInfo(type + (available ? "" : "    可编辑窗口，尚缺少 64 位原生组件实现。"));
        });
    }
    toolGrid->parentWidget()->setMinimumSize(toolGrid->minimumSize());
}
void Workbench::setupProperties() {
    auto panel = new QWidget;
    auto wrap = new QVBoxLayout(panel);
    wrap->setSpacing(2);
    wrap->setContentsMargins(1, 1, 1, 1);
    objects = new QComboBox;
    events = new QComboBox;
    objects->setObjectName("componentSelector");
    events->setObjectName("eventSelector");
    props = new QTableWidget(0, 2);
    props->setObjectName("propertyGrid");
    props->horizontalHeader()->hide();
    props->verticalHeader()->hide();
    props->setColumnWidth(0, 87);
    props->verticalHeader()->setMinimumSectionSize(17);
    props->verticalHeader()->setDefaultSectionSize(19);
    props->horizontalHeader()->setStretchLastSection(true);
    props->setSelectionMode(QAbstractItemView::SingleSelection);
    props->setEditTriggers(QAbstractItemView::AllEditTriggers);
    props->setGridStyle(Qt::SolidLine);
    props->setStyleSheet("QTableView {gridline-color: #b0b0b0;}");
    wrap->addWidget(objects);
    wrap->addWidget(props);
    wrap->addWidget(events);
    left->addTab(panel, art().strip(146, 2), "属性");
    connect(objects, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        if (auto d = designer())
            d->select(i - 1);
    });
    connect(events, qOverload<int>(&QComboBox::activated), this, [this](int i) {
        if (i > 0)
            guarded([&] { goToEvent(events->itemText(i)); });
    });
    connect(props, &QTableWidget::cellChanged, this, [this](int row, int col) {
        auto d = designer();
        if (!d || col != 1 || !props->item(row, 0))
            return;
        auto key = props->item(row, 0)->text();
        auto text = props->item(row, col)->text();
        guarded([&] {
            QJsonValue v = text;
            if (numericKeys.contains(key) ||
                rt::range::designDefaults(d->selected().value("类型").toString()).value(key).isDouble() ||
                (d->selected()["类型"] == "超级菜单" &&
                 (menu::colors.contains(key) || key == "菜单条底图")) ||
                (d->selected()["类型"] == "表格" && key == "表格线颜色") ||
                (d->selected()["类型"] == "通用提供者" && (key == "初始行数" || key == "初始列数"))) {
                bool ok = false;
                v = text.toInt(&ok);
                require(ok, "请输入整数");
                if (key == "字体大小" && d->selected()["类型"] == "超文本浏览框")
                    require(v.toInt() >= 0 && v.toInt() <= 4, "浏览框字体大小应为 0 到 4 之间的整数");
            } else if (boolKeys.contains(key)) {
                require(QStringList{"真", "假", "1", "0"}.contains(text), "请输入真或假");
                v = (text == "真" || text == "1");
            }
            d->setPropertyValue(key, v);
        });
        QTimer::singleShot(0, this, [this] { refreshProps(); });
    });
}
void Workbench::refreshProps() {
    auto d = designer();
    if (!d || props->property("updating").toBool())
        return;
    props->setProperty("updating", true);
    QSignalBlocker block(props);
    auto c = d->selected();
    int row = props->currentRow(), pos = props->verticalScrollBar()->value();
    auto type = c["类型"].toString("窗口");
    const auto defaults = type == "标签" ? rt::labelDefaults() : rt::range::designDefaults(type);
    for (auto it = defaults.constBegin(); it != defaults.constEnd(); ++it)
        if (!c.contains(it.key()))
            c[it.key()] = it.value();
    objects->clear();
    events->clear();
    objects->addItem(d->data()["名称"].toString() + "  窗口");
    for (auto item : d->data()["组件"].toArray()) {
        auto w = item.toObject();
        objects->addItem(w["名称"].toString() + "  " + w["类型"].toString());
    }
    objects->setCurrentIndex(d->selectedIndex() + 1);
    procedures->setCurrentIndex(d->selectedIndex() + 1);
    Library lib;
    for (const auto &dep : dependencies.items)
        if (dep.library.types.contains(type)) {
            lib = dep.library;
            break;
        }
    auto index = lib.types.indexOf(type) + 1;
    auto keys = type == "菜单"
                    ? QStringList{"名称", "备注", "标题", "层次", "快捷键", "可视", "禁止", "选中"}
                    : baseKeys;
    if (type == "窗口")
        keys << "菜单";
    if (type == "状态条")
        keys << "栏目";
    for (auto k : lib.props.value(index)) {
        if (k == "类型" &&
            (type == "超级链接框" || type == "动画物体" || type == "图形按钮" || type == "组合框" ||
             type == "超级列表框" || type == "通用对话框" || type == "驱动器框"))
            k = "类型值";
        if (k == "项目" && type == "状态条")
            k = "栏目";
        if (!k.isEmpty() && k != "类型" && !keys.contains(k))
            keys << k;
    }
    for (auto k : {"列表项目", "页标题"})
        if (c.contains(k) && !keys.contains(k))
            keys << k;
    if ((type == "组合框" || type == "列表框" || type == "选择列表框") && !keys.contains("项目数值"))
        keys << "项目数值";
    for (auto k : {"标题", "内容", "时钟周期"})
        if (c.contains(k) && !keys.contains(k))
            keys << k;
    props->setRowCount(0);
    props->setRowCount(keys.size());
    for (int i = 0; i < keys.size(); ++i) {
        auto caption = new QTableWidgetItem(keys[i]);
        caption->setFlags(Qt::ItemIsEnabled);
        caption->setForeground(QColor("#002f89"));
        caption->setBackground(QColor("#d4e4ec"));
        props->setItem(i, 0, caption);
        auto v = c.value(keys[i]);
        auto k = keys[i];
        if (auto widget = bindingEditor(
                d, c, k, [this, d, k, selection = d->selectedIndex()](const QJsonValue &value) {
                    if (props->property("updating").toBool() || designer() != d ||
                        d->selectedIndex() != selection)
                        return;
                    if (d->selected().value(k) != value)
                        guarded([&] { d->setPropertyValue(k, value); });
                })) {
            widget->setObjectName("edit_" + k);
            widget->setAccessibleName(k);
            props->setCellWidget(i, 1, widget);
            continue;
        }
        if (type == "超文本浏览框" && k == "字体大小" && !c.contains(k))
            v = 2;
        static const auto pictureTypes =
            Str("按钮 选择框 单选框 图形按钮 图片框 画板 标签 动画框 动画物体 树型框 工具条 超级列表框 状态条 超级按钮 卷帘式菜单 高级选择夹 超级菜单 高级影像框")
                .split(' ');
        static const auto fontTypes =
            Str("打印机 按钮 选择框 单选框 分组框 标签 透明标签 编辑框 画板 动画框 动画物体 树型框 工具条 超级列表框 状态条 列表框 组合框 选择列表框 超级链接框 超级编辑框 超级按钮 IP编辑框 高级选择夹 卷帘式菜单")
                .split(' ');
        if (pictureTypes.contains(type) &&
            (k == "底图" || k.endsWith("图片") || k.endsWith("图片组") || k.endsWith("声音"))) {
            auto label = v.toString().isEmpty() ? Str("（无）") : QFileInfo(v.toString()).fileName();
            auto button = new QPushButton(label + " ...");
            button->setObjectName("edit_" + k);
            button->setToolTip(v.toString());
            connect(button, &QPushButton::clicked, this,
                    [this, k] { guarded([&] { chooseResource(k); }); });
            props->setCellWidget(i, 1, button);
            continue;
        }
        if (k == "配色方案" && type == "超级菜单") {
            auto choices = new QComboBox;
            choices->setObjectName("edit_" + k);
            choices->addItem("自定义");
            for (int n = 1; n <= 6; ++n) {
                QPixmap icon(40, 14);
                QPainter painter(&icon);
                for (int i = 0; i < 4; ++i)
                    painter.fillRect(10 * i, 0, 10, 14, rt::rgbOf(menu::schemes[n - 1][i + 3]));
                painter.end();
                choices->addItem(QIcon(icon), "方案 " + Str::number(n));
            }
            choices->setIconSize({40, 14});
            choices->setCurrentIndex(v.toInt(1));
            connect(choices, qOverload<int>(&QComboBox::activated), this, [this, k](int n) {
                if (auto d = designer())
                    guarded([&] { d->setPropertyValue(k, n); });
            });
            props->setCellWidget(i, 1, choices);
            continue;
        }
        if ((k == "字体" && fontTypes.contains(type)) || (type == "超级菜单" && k == "菜单项字体")) {
            auto raw = Bytes::fromHex(c["字体数据"].toString().toLatin1());
            auto button = new QPushButton(
                (raw.isEmpty() ? Str("（默认）") : rt::logFont(raw, d->font()).family()) + " ...");
            button->setObjectName("edit_" + k);
            connect(button, &QPushButton::clicked, this, [this] { guarded([&] { chooseFont(); }); });
            props->setCellWidget(i, 1, button);
            continue;
        }
        if (k == "菜单" || (type == "超级菜单" && k == "菜单项图片索引") ||
            (k == "项目" && type == "树型框") || (k == "栏目" && type == "状态条") ||
            (k == "工具条按钮" && type == "工具条") ||
            (type == "超级列表框" && (k == "报表列" || k == "表项"))) {
            int count = v.toArray().size();
            if (k == "菜单")
                for (auto item : c["组件"].toArray())
                    count += item.toObject()["类型"] == "菜单";
            auto button = new QPushButton(Str("(%1 项) ...").arg(count));
            button->setObjectName("edit_" + k);
            connect(button, &QPushButton::clicked, this, [this, k] {
                if (auto d = designer())
                    d->editCollection(k);
            });
            props->setCellWidget(i, 1, button);
            continue;
        }
        if (keys[i] == "列表项目" || keys[i] == "页标题" ||
            (keys[i] == "项目数值" && (type == "组合框" || type == "列表框" || type == "选择列表框"))) {
            auto button = new QPushButton(Str("(%1 项) ...").arg(v.toArray().size()));
            button->setObjectName("edit_" + keys[i]);
            auto key = keys[i];
            connect(button, &QPushButton::clicked, this, [this, key] {
                auto d = designer();
                if (!d)
                    return;
                QStringList lines;
                bool numeric = key == "项目数值";
                for (auto item : d->selected()[key].toArray())
                    lines << (numeric ? Str::number(item.toInt()) : item.toString());
                QDialog dialog(this);
                dialog.setWindowTitle("编辑" + key);
                dialog.resize(364, 300);
                auto layout = new QVBoxLayout(&dialog);
                layout->addWidget(
                    new QLabel(numeric ? Str("按项目顺序每行输入一个整数，空行按 0 处理")
                                       : "每行输入一个" + Str(key == "页标题" ? "子夹标题" : "项目")));
                auto edit = new QPlainTextEdit(lines.join('\n'));
                edit->setObjectName("listEditor");
                edit->setLineWrapMode(QPlainTextEdit::NoWrap);
                layout->addWidget(edit, 1);
                auto buttons = new QDialogButtonBox;
                auto accept = buttons->addButton("确定", QDialogButtonBox::AcceptRole);
                accept->setDefault(true);
                buttons->addButton("取消", QDialogButtonBox::RejectRole);
                layout->addWidget(buttons);
                List values;
                connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
                    auto contents = edit->toPlainText();
                    auto lines = contents.isEmpty() ? QStringList{} : contents.split('\n');
                    auto invalid = [&](const Str &message, int line) {
                        QMessageBox::warning(&dialog, "编辑" + key, message);
                        edit->setTextCursor(QTextCursor(edit->document()->findBlockByNumber(line)));
                        edit->setFocus();
                    };
                    if (lines.size() > 65535)
                        return invalid("项目过多", 65535);
                    if (key == "页标题" && lines.isEmpty())
                        return invalid("选择夹至少需要一页", 0);
                    values = {};
                    for (int n = 0; n < lines.size(); ++n) {
                        if (!numeric) {
                            values.append(lines[n]);
                            continue;
                        }
                        auto text = lines[n].trimmed();
                        bool ok = true;
                        int value = text.isEmpty() ? 0 : text.toInt(&ok);
                        if (!ok)
                            return invalid(Str("第 %1 行需要 32 位有符号整数。").arg(n + 1), n);
                        values.append(value);
                    }
                    dialog.accept();
                });
                connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
                edit->setFocus();
                if (dialog.exec())
                    guarded([&] { d->setPropertyValue(key, values); });
            });
            props->setCellWidget(i, 1, button);
            continue;
        }
        Str value = v.toVariant().toString();
        if (boolKeys.contains(keys[i])) {
            static const auto defaults =
                Str("隐藏选择 可视 播放动画 控制按钮 可否移动 单一选择 表头可单击 显示加减框 显示连线 自动排列图标 标题自动换行 手形指针 标注非热点 标注热点 平面 上边线 允许多行 尺寸调节器 通常 存档 只读 文件必须存在 文件覆盖提示 目录必须存在")
                    .split(' ');
            value = v.toBool(defaults.contains(keys[i])) ? "真" : "假";
        }
        auto item = new QTableWidgetItem(value);
        if ((type == "超文本浏览框" && (k == "状态条文本" || k == "标题" || k == "允许设计时预览")) ||
            v.isArray() || v.isObject() ||
            (!c.contains(keys[i]) && !baseKeys.contains(keys[i]) && !boolKeys.contains(keys[i]) &&
             !numericKeys.contains(keys[i]) &&
             !QStringList{"地址", "打印作业名", "内容", "密码遮盖字符", "标题", "文字", "Internet地址",
                          "电子信箱地址", "图片", "过滤器", "初始目录", "文件名", "默认文件后缀",
                          "字体名称", "帮助文件名", "通配符", "驱动器"}
                  .contains(keys[i]))) {
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            item->setToolTip("此属性暂未提供编辑");
            item->setBackground(QColor("#f1f1f1"));
        }
        props->setItem(i, 1, item);
    }
    if (row >= 0 && row < keys.size())
        props->setCurrentCell(row, 0);
    props->verticalScrollBar()->setValue(pos);
    auto names = lib.eventNames(index);
    if (!names.contains(Library::primaryEvent(type)))
        names.prepend(Library::primaryEvent(type));
    names.removeAll("");
    names.removeDuplicates();
    events->addItem("选择要编辑的事件…");
    events->addItems(names);
    props->setProperty("updating", false);
}

Workbench::PreparedLibrary Workbench::prepareLibrary(const Project &p, const MacroTarget &target,
                                                     std::function<void()> indexing,
                                                     const Dependencies *resolved) {
    PreparedLibrary result;
    try {
        result.dependencies = resolved ? *resolved : Dependencies::inspect(p, target);
    } catch (const Error &x) {
        result.error = x.message;
        Dependency builtin;
        builtin.library = Library::load(libraryPath(p.entryPath), "krnln");
        result.dependencies.items << builtin;
    }
    if (indexing)
        indexing();
    QVector<Library> sdk;
    for (const auto &d : result.dependencies.items)
        if (d.kind == DependencyKind::Library && d.owner.isEmpty())
            sdk << d.library;
    result.symbols.target = target;
    result.symbols.reset(p, sdk);
    for (const auto &m : result.dependencies.modules)
        result.exports << result.symbols.addModule(m.project, QFileInfo(m.path).fileName());
    return result;
}
void Workbench::fillLibrary(PreparedLibrary *prepared) {
    ++revision;
    scanPending = false;
    reindex.stop();
    PreparedLibrary local;
    if (!prepared) {
        local = prepareLibrary(project, buildTarget);
        prepared = &local;
    }
    libraryCommands.clear();
    libraries->clear();
    QVector<Library> sdk;
    dependencies = std::move(prepared->dependencies);
    prepared->symbols.settings = symbols.settings;
    symbols = std::move(prepared->symbols);
    if (prepared->error.isEmpty())
        refreshPlatforms();
    else {
        platforms->setText("依赖声明需要修正");
        platforms->setToolTip(prepared->error);
    }
    auto link = [&](QTreeWidgetItem *item, const Symbol &symbol) {
        if (symbol.file.isEmpty())
            return;
        libraryCommands.insert(item, symbol);
        item->setToolTip(0, "Shift+双击、Ctrl+单击或 Ctrl+B 查看实现\n" +
                                QDir::toNativeSeparators(symbol.file) + "    第 " +
                                Str::number(symbol.line) + " 行");
    };
    for (auto &dependency : dependencies.items) {
        if (dependency.kind != DependencyKind::Library || !dependency.owner.isEmpty())
            continue;
        auto lib = dependency.library;
        sdk << lib;
        auto label = dependency.description;
        if (label.isEmpty())
            label = lib.caption.isEmpty() ? lib.name : lib.caption;
        if (label.isEmpty())
            label = dependency.name;
        auto root = node(libraries->invisibleRootItem(), label, 0);
        if (sourceReference(dependency))
            root->setData(0, Qt::UserRole + 5, dependency.key);
        if (!lib.sourceProject.isEmpty()) {
            auto doc = "源码支持库    " + QDir::toNativeSeparators(lib.sourceProject) +
                       "\nShift+双击或 Ctrl+B 查看命令实现";
            root->setToolTip(0, doc);
            root->setData(0, Qt::UserRole, doc);
        }
        if (sdk.size() == 1)
            root->setExpanded(true);
        if (dependency.missing()) {
            root->setText(0, label + " （未定位）");
            root->setForeground(0, Qt::darkRed);
            root->setToolTip(0, dependency.problem);
        }
        auto cmd = [&](QTreeWidgetItem *parent, int i) {
            auto s = lib.commands.value(i);
            if (s.isEmpty() || lib.group.value(i, 1) == 0)
                return;
            auto owner = lib.group.value(i) < 0 ? parent->text(0) : Str{};
            auto command = Symbol::command(lib, i, owner);
            auto child = node(parent, s, 3, command.description());
            link(child, command);
            Str text = s + " ()";
            static const QMap<Str, Str> pairs{
                {"如果", "否则\n\n.如果结束"},   {"如果真", "如果真结束"},
                {"判断", "默认\n\n.判断结束"},   {"计次循环首", "计次循环尾 ()"},
                {"变量循环首", "变量循环尾 ()"}, {"判断循环首", "判断循环尾 ()"},
                {"循环判断首", "循环判断尾 ()"}};
            if (pairs.contains(s))
                text = "." + (s == "判断" ? "判断开始" : s) + Str(" ()\n\n.") + pairs[s];
            child->setData(0, Qt::UserRole + 2, text);
        };
        for (const auto &group : lib.commandGroups()) {
            auto parent = node(root, group.name, 2);
            for (int id : group.ordinals)
                cmd(parent, id);
        }
        auto types = node(root, "数据类型", 4);
        for (int i = 0; i < lib.types.size(); ++i) {
            auto type = lib.types[i];
            if (type.isEmpty())
                continue;
            auto dataType = Symbol::record(lib, i + 1);
            auto t = node(types, type, 5, dataType.description());
            link(t, dataType);
            for (auto index : lib.members.value(i + 1))
                cmd(t, index);
            const auto fields = lib.props.value(i + 1);
            for (int j = 0; j < fields.size(); ++j)
                if (!fields[j].isEmpty()) {
                    auto field = Symbol::field(lib, i + 1, j);
                    link(node(t, field.name, 6, field.description()), field);
                }
        }
        QMap<Str, QTreeWidgetItem *> wrapped;
        for (auto &item : lib.completions) {
            if (item.owner.isEmpty())
                wrapped[item.name] = node(types, item.name, 5, item.help);
            else
                node(wrapped.value(item.owner, types), item.name, 6, item.help);
        }
        auto constants = node(root, "常量", 7);
        for (int i = 0; i < lib.constants.size(); ++i)
            if (!lib.constants[i].isEmpty()) {
                auto constant = Symbol::constant(lib, i);
                auto item = node(constants, constant.name, 8, constant.description());
                item->setData(0, Qt::UserRole + 2, "#" + constant.name);
                link(item, constant);
            }
    }
    refreshPalette(sdk);
    refreshLibraryPages(true);
    auto addModule = [&](const QVector<Symbol> &items, const Str &name, const Str &location, bool cached) {
        auto root =
            node(libraries->invisibleRootItem(), name + (cached ? " （已保存接口）" : ""), 0, location);
        root->setToolTip(0, location);
        if (cached)
            root->setForeground(0, Qt::darkRed);
        QMap<Str, QTreeWidgetItem *> types, groups;
        for (auto &s : items) {
            auto group = s.owner.isEmpty() ? s.category : s.owner;
            QTreeWidgetItem *parent = root;
            if (!s.owner.isEmpty())
                parent = types.value(s.owner, root);
            else if (s.category != "子程序") {
                if (!groups.contains(group))
                    groups[group] = node(root, group, 4);
                parent = groups[group];
            }
            auto doc = s.description();
            if (cached)
                doc += "\n已保存的模块接口，定位 .ec 后可使用模块实现。";
            auto item = node(parent, s.name, s.callable ? 3 : 6, doc);
            if (!s.sourceProject.isEmpty())
                link(item, s);
            item->setData(0, Qt::UserRole + 3, s.unit);
            item->setData(0, Qt::UserRole + 4, s.owner);
            if (s.category == "类" || s.category == "数据类型")
                types[s.name] = item;
            if (s.owner.isEmpty() && s.callable)
                item->setData(0, Qt::UserRole + 2, s.name + " ()");
        }
        return root;
    };
    for (int i = 0; i < dependencies.modules.size(); ++i) {
        const auto &m = dependencies.modules.at(i);
        addModule(prepared->exports.at(i), QFileInfo(m.path).fileName(), m.path, false);
    }
    for (const auto &d : dependencies.items) {
        if (d.kind != DependencyKind::Module || !d.missing() || !d.owner.isEmpty() || d.key.isEmpty())
            continue;
        auto ref = project.index.value("模块").toArray().at(d.key.toInt()).toObject();
        if (ref["接口"].toObject().isEmpty())
            continue;
        auto name = QFileInfo(d.requested).fileName();
        auto root = addModule(symbols.addModule(moduleInterface(ref), name, true), name, d.problem, true);
        root->setData(0, Qt::UserRole + 5, d.key);
        root->setToolTip(0, d.problem + "\n双击定位此模块");
    }
}
void Workbench::refreshIndex() {
    symbols.updateForms(project);
    for (auto it = editors.cbegin(); it != editors.cend(); ++it)
        if (symbols.update(it.key(), it.value()->source()))
            it.value()->refreshColors();
    QSet<Str> expanded;
    for (QTreeWidgetItemIterator it(program); *it; ++it)
        if ((*it)->isExpanded())
            expanded.insert((*it)->text(0));
    QSignalBlocker quiet(program);
    auto scroll = program->verticalScrollBar()->value();
    auto previous = program->currentItem() ? program->currentItem()->text(0) : Str{};
    program->clear();
    files->clear();
    auto root = node(program->invisibleRootItem(), "程序数据", 4);
    auto windows = node(root, "窗口", 1);
    auto constants = node(root, "常量表...", 6);
    auto assets = node(root, "资源表", 8);
    auto modules = node(root, "模块引用表", 0);
    auto external = node(root, "外部文件记录表", 6);
    modules->setData(0, Qt::UserRole + 4, true);
    for (auto &d : dependencies.items)
        if (d.owner.isEmpty() && d.kind == DependencyKind::Module) {
            auto child = node(modules, d.name + (d.missing() ? " （未定位）" : ""), d.missing() ? 8 : 2);
            child->setToolTip(0, d.missing() ? d.problem : d.path);
            child->setData(0, Qt::UserRole + 4, true);
            child->setData(0, Qt::UserRole + 5, d.key);
            if (d.missing())
                child->setForeground(0, Qt::darkRed);
        }
    int position = 0;
    auto beforeWindows = [&](QTreeWidgetItem *item) {
        root->takeChild(root->indexOfChild(item));
        root->insertChild(position++, item);
    };
    for (auto &f : project.editableSources()) {
        if (!editors.contains(f) && symbols.fileSymbols(f).isEmpty())
            symbols.update(f, utf8(project.files.value(f)));
        QTreeWidgetItem *unit = nullptr, *group = nullptr;
        bool found = false;
        for (const auto &s : symbols.fileSymbols(f)) {
            const auto &tag = s.category;
            if (tag == "子程序" && unit) {
                auto child = node(unit, s.name, 3, f, s.line);
                child->setToolTip(0, (s.modifiers + " " + s.description()).trimmed());
            } else if (tag == "类" || tag == "程序集") {
                unit = node(root, s.name, 2, f, s.line);
                if (tag == "类") {
                    unit->setIcon(0, art().completion(s));
                    unit->setToolTip(0, "类 " + s.name + (s.type.isEmpty() ? "" : "  基类 " + s.type) +
                                            "  " + s.modifiers);
                }
                files->addItem(tag == "类" ? art().completion(s) : art().strip(146, 1), s.name, f);
                files->setItemData(files->count() - 1, s.line, Qt::UserRole + 1);
                beforeWindows(unit);
                found = true;
            } else if (tag == "常量" || tag == "外部文件" || tag == "长文本" || tag == "声音" ||
                       tag == "图片") {
                auto parent = tag == "常量" ? constants : tag == "外部文件" ? external : assets;
                node(parent, s.name, tag == "常量" ? 8 : 7, f, s.line);
                found = true;
            } else if (tag == "DLL命令" || tag == "外部命令" || tag == "全局变量" || tag == "数据类型") {
                if (!group)
                    group = node(root, display(f), 6, f, s.line);
                node(group, s.name, tag.endsWith("命令") ? 3 : 5, f, s.line);
                found = true;
            }
        }
        if (!unit)
            files->addItem(art().strip(146, 1), display(f), f);
        if (!found)
            node(root, display(f), 6, f);
    }
    for (auto &f : project.paths("窗口")) {
        auto form = json(project.files[f]);
        auto name = form["名称"].toString();
        files->addItem(art().strip(146, 2), name, f);
        auto w = node(windows, name, 1, f);
        auto controls = form["组件"].toArray();
        Hierarchy hierarchy(controls);
        QVector<QTreeWidgetItem *> entries(controls.size(), nullptr);
        for (int i : hierarchy.order) {
            auto obj = controls.at(i).toObject();
            int parent = hierarchy.nodes.at(i).parent;
            auto leaf =
                node(parent < 0 || !entries[parent] ? w : entries[parent], obj["名称"].toString(), 1, f);
            leaf->setIcon(0, art().widget(obj["类型"].toString()));
            leaf->setData(0, Qt::UserRole + 3, i);
            entries[i] = leaf;
        }
    }
    for (auto &f : project.localResources())
        node(assets, QFileInfo(f).fileName(), 7, f);
    QVector<QPair<Str, Json>> snapshots;
    bool hasLibrary = !project.index.value("源码支持库").toArray().isEmpty();
    for (const auto &path : project.paths("支持库")) {
        const auto lib = json(project.files.value(path));
        if (lib["名称"].toString().compare("krnln", Qt::CaseInsensitive))
            hasLibrary = true;
        snapshots.append(qMakePair(path, lib));
    }
    if (hasLibrary) {
        auto libs = node(root, "支持库", 0);
        libs->setData(0, Qt::UserRole + 4, true);
        QSet<Str> active;
        for (const auto &d : dependencies.items) {
            if (d.kind != DependencyKind::Library || !d.owner.isEmpty())
                continue;
            active.insert(d.key);
            if (!sourceReference(d))
                continue;
            auto item = node(libs, d.name + (d.missing() ? " （未定位）" : " （源码）"), 0);
            item->setToolTip(0, d.missing() ? d.problem : QDir::toNativeSeparators(d.path));
            item->setData(0, Qt::UserRole + 4, true);
            item->setData(0, Qt::UserRole + 5, d.key);
            if (d.missing())
                item->setForeground(0, Qt::darkRed);
        }
        for (const auto &[f, lib] : snapshots) {
            auto label = lib["说明"].toString();
            if (label.isEmpty())
                label = lib["名称"].toString(display(f));
            const bool inactive = lib["按源码引用"].toBool() && !active.contains(f);
            auto child = node(libs, label + (inactive ? " （本机未启用）" : ""), 0, f);
            if (inactive) {
                child->setForeground(0, program->palette().color(QPalette::Disabled, QPalette::Text));
                child->setToolTip(0, "仅在选中对应 .支持库 声明时生效。按 Alt+L 可切换检查目标。");
            }
        }
    }
    for (QTreeWidgetItemIterator it(program); *it; ++it) {
        if (expanded.contains((*it)->text(0)) || (*it) == root)
            (*it)->setExpanded(true);
        if ((!previous.isEmpty() && (*it)->text(0) == previous) ||
            (previous.isEmpty() && (*it)->data(0, Qt::UserRole) == currentFile() &&
             (*it)->parent() == root))
            program->setCurrentItem(*it);
    }
    program->verticalScrollBar()->setValue(scroll);
    updateNavigation();
}
} // namespace e::ide
