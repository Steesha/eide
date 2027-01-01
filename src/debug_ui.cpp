#include "workbench.hpp"
#include "program_environment.hpp"

namespace e::ide {
namespace {
QTreeWidget *table(QTabWidget *tabs, int index, const Str &title, const QStringList &columns) {
    auto tree = new QTreeWidget;
    tree->setObjectName(title);
    tree->setHeaderLabels(columns);
    tree->setUniformRowHeights(true);
    tree->setIndentation(16);
    tree->setRootIsDecorated(index != 2);
    tree->setAllColumnsShowFocus(true);
    tree->setEditTriggers(QAbstractItemView::NoEditTriggers);
    tree->header()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    tree->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree->setSelectionMode(QAbstractItemView::SingleSelection);
    tabs->addTab(tree, art().strip(148, index == 3 ? 4 : index == 4 ? 3 : index), title);
    return tree;
}
void fillValue(QTreeWidgetItem *item, const Json &v) {
    item->setText(0, v["name"].toString());
    item->setText(1, v["value"].toString());
    item->setToolTip(1, item->text(1));
    item->setText(2, v["type"].toString());
    item->setText(3, v["scope"].toString());
    for (auto child : v["children"].toArray())
        fillValue(new QTreeWidgetItem(item), child.toObject());
}
Str pathOf(const QTreeWidgetItem *item) {
    Str result = item->text(0);
    while ((item = item->parent()))
        result = item->text(0) + (result.startsWith('[') ? "" : ".") + result;
    return result;
}
// Only inspect the runtime's snapshot. A breakpoint expression must not call
// the debuggee, mutate variables or dereference addresses in the IDE process.
void validateCondition(const Expr &x) {
    if (x.kind == Expr::Operator)
        require(QStringList{"负", "且", "或", "＝", "≠", "＜", "＞", "≤", "≥"}.contains(x.text),
                "不支持的断点运算符 " + x.text);
    else
        require(x.kind == Expr::Name || x.kind == Expr::Member || x.kind == Expr::Index ||
                    x.kind == Expr::Number || x.kind == Expr::String || x.kind == Expr::Boolean,
                "断点条件只能使用变量、常量值和比较，不能调用命令。");
    for (auto &child : x.args)
        validateCondition(child);
}
struct Condition {
    QMap<Str, Str> values;
    void add(const Json &v, const Str &parent = {}) {
        auto name = v["name"].toString().toCaseFolded();
        if (!parent.isEmpty())
            name = parent + (name.startsWith('[') ? "" : ".") + name;
        if (values.contains(name))
            return;
        values.insert(name, v["value"].toString());
        for (auto child : v["children"].toArray())
            add(child.toObject(), name);
    }
    Str path(const Expr &x) const {
        if (x.kind == Expr::Name)
            return x.text;
        if (x.kind == Expr::Member)
            return path(x.args[0]) + "." + x.text;
        require(x.kind == Expr::Index, "无效的变量名 " + x.format());
        return path(x.args[0]) + "[" + value(x.args[1]) + "]";
    }
    static int compare(const Str &a, const Str &b) {
        if (a.startsWith("“") && b.startsWith("“"))
            return a.compare(b);
        if ((a == "真" || a == "假") && (b == "真" || b == "假"))
            return (a == "真") - (b == "真");
        bool av, bv;
        auto i = a.toLongLong(&av), j = b.toLongLong(&bv);
        if (av && bv)
            return (i > j) - (i < j);
        auto m = a.toDouble(&av), n = b.toDouble(&bv);
        require(av && bv, "条件中的值无法比较 " + a + " 和 " + b);
        return (m > n) - (m < n);
    }
    bool test(const Expr &x) const {
        auto s = value(x);
        if (s == "真" || s == "假")
            return s == "真";
        return compare(s, "0") != 0;
    }
    Str value(const Expr &x) const {
        if (x.kind == Expr::Boolean || x.kind == Expr::Number)
            return x.text;
        if (x.kind == Expr::String)
            return "“" + x.text + "”";
        if (x.kind != Expr::Operator) {
            auto key = path(x).toCaseFolded();
            auto s = values.value(key);
            require(!s.isEmpty() && !s.endsWith("…”"), "当前变量表中没有完整的值 " + key);
            return s;
        }
        if (x.text == "负") {
            auto s = value(x.args[0]);
            return s.startsWith('-') ? s.mid(1) : "-" + s;
        }
        if (x.text == "且" || x.text == "或") {
            bool any = x.text == "或";
            for (auto &a : x.args)
                if (test(a) == any)
                    return any ? "真" : "假";
            return any ? "假" : "真";
        }
        int c = compare(value(x.args[0]), value(x.args[1]));
        bool result = x.text == "＝"   ? c == 0
                      : x.text == "≠"  ? c != 0
                      : x.text == "＜" ? c < 0
                      : x.text == "＞" ? c > 0
                      : x.text == "≤"  ? c <= 0
                                       : c >= 0;
        return result ? "真" : "假";
    }
};
} // namespace
void Workbench::editCondition() {
    QPointer<Editor> page = editor();
    int line = page ? page->executableLine() : 0;
    if (!line) {
        showInfo("请将光标移至可执行的语句。");
        return;
    }
    auto entries = page->breakpointConditions();
    bool ok = false;
    auto input =
        QInputDialog::getText(this, "条件断点",
                              "输入变量名或比较条件，如 下标 ＝ 3。可用 且、或 组合，留空设为普通断点。",
                              QLineEdit::Normal, entries.value(line), &ok)
            .trimmed();
    if (!page || !ok)
        return;
    if (input.isEmpty())
        entries.remove(line);
    else {
        validateCondition(expression(input));
        entries[line] = input;
    }
    auto marks = page->breakpoints();
    marks.insert(line);
    page->setBreakpoints(marks);
    page->setBreakpointConditions(entries);
    updateBreakpoints();
}
bool Workbench::checkCondition(const Json &frame) {
    auto text = conditions.value(frame["file"].toString()).value(frame["line"].toInt());
    if (text.isEmpty())
        return true;
    try {
        Condition c;
        for (auto local : frame["locals"].toArray())
            c.add(local.toObject());
        for (auto item : sharedVariables) {
            auto shared = item.toObject();
            auto owner = shared["unit"].toString();
            if (owner.isEmpty() || !owner.compare(frame["unit"].toString(), Qt::CaseInsensitive))
                c.add(shared);
        }
        auto x = expression(text);
        validateCondition(x);
        return c.test(x);
    } catch (const Error &err) {
        log->appendPlainText("无法计算断点条件，已暂停。" + err.message);
        return true;
    }
}
void Workbench::createDebugPanes() {
    calls = table(bottom, 2, "调用表", {"子程序", "程序集", "源码文件", "行号"});
    calls->setColumnWidth(0, 205);
    calls->setColumnWidth(1, 195);
    calls->setColumnWidth(2, 360);
    watches = table(bottom, 3, "监视表", {"表达式", "值", "数据类型", "范围"});
    variables = table(bottom, 4, "变量表", {"变量名", "值", "数据类型", "范围"});
    for (auto tree : {watches, variables}) {
        tree->setColumnWidth(0, 222);
        tree->setColumnWidth(1, 332);
        tree->setColumnWidth(2, 154);
    }
    connect(calls, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *item) {
        if (item && paused)
            showFrame(calls->indexOfTopLevelItem(item));
    });
    connect(variables, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int column) {
        if (item && (column || item->childCount() == 0))
            addWatch(pathOf(item));
    });
    connect(watches, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item, int column) {
        if (item && !item->parent() && column == 0)
            watches->editItem(item, 0);
    });
    connect(watches, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *, int col) {
        if (col == 0)
            QTimer::singleShot(0, this, [this] { updateWatches(); });
    });
    auto remove = new QAction("删除监视", watches);
    remove->setShortcuts({QKeySequence(Qt::Key_Delete), QKeySequence(Qt::Key_Backspace)});
    remove->setShortcutContext(Qt::WidgetShortcut);
    watches->addAction(remove);
    watches->setContextMenuPolicy(Qt::ActionsContextMenu);
    connect(remove, &QAction::triggered, this, [this] {
        auto item = watches->currentItem();
        if (!item || item->parent())
            return;
        delete item;
        updateWatches();
    });
}
void Workbench::debugActions(bool idle) {
    if (idle) {
        runToFile.clear();
        runToLine = 0;
    }
    const bool run = runnable() && buildTarget.runnableHere() && (idle || paused);
    runAction->setEnabled(run);
    runAction->setToolTip(!buildTarget.runnableHere() && runnable()
                              ? "本机不能运行 " + buildTarget.name() + "。请编译后在目标系统运行。"
                          : project.index["类型"] == "易模块" ? "从易模块初始化入口运行，保留临时子程序。"
                                                              : Str("运行"));
    runAction->setText(paused ? "继续运行(&R)" : "运行(&R)");
    stopAction->setEnabled(!idle);
    stepIntoAction->setEnabled(run);
    stepOverAction->setEnabled(run);
    runToAction->setEnabled(run);
    executionAction->setEnabled(paused);
    applyShortcuts();
    deleteLineAction->setEnabled(idle && !libraryPages.contains(currentFile()));
    stepOutAction->setEnabled(paused && frames.size() > 1);
    pauseAction->setEnabled(!idle && !paused && debugSocket);
    checkAction->setEnabled(idle);
    buildAction->setEnabled(idle);
    targetMenu->setEnabled(idle && projectOpen);
    cmakeMenu->setEnabled(idle && projectOpen);
    updateTitle();
}
void Workbench::listenForDebugger() {
    debugServer.setSocketOptions(QLocalServer::UserAccessOption);
    auto name = "ecc-" + QUuid::createUuid().toString(QUuid::Id128);
    require(debugServer.listen(name), "无法建立调试连接 " + debugServer.errorString());
    connect(&debugServer, &QLocalServer::newConnection, this, [this] {
        if (debugSocket)
            return;
        debugSocket = debugServer.nextPendingConnection();
        if (!debugSocket)
            return;
        debugServer.close();
        connect(debugSocket, &QLocalSocket::readyRead, this, &Workbench::onDebugMessage);
        onDebugMessage();
    });
    auto env = programEnvironment(buildTarget);
    env.insert("ECC_DEBUG_PIPE", name);
    env.insert("ECC_RUN_DIRECTORY", process.workingDirectory());
    process.setProcessEnvironment(env);
}
void Workbench::disconnectDebugger() {
    if (debugSocket) {
        auto pipe = debugSocket.data();
        debugSocket.clear();
        pipe->disconnect(this);
        pipe->abort();
        pipe->deleteLater();
    }
    debugServer.disconnect(this);
    debugServer.close();
    paused = false;
    statusBar()->clearMessage();
    debugMode = "run";
    runToFile.clear();
    runToLine = 0;
    frames = {};
    sharedVariables = {};
    for (auto page : editors)
        page->setExecutionLine(0);
    calls->clear();
    variables->clear();
    updateWatches();
}
void Workbench::sendDebug(Json message) {
    if (!debugSocket)
        return;
    debugSocket->write(QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n');
    debugSocket->flush();
}
void Workbench::updateBreakpoints() {
    for (auto i = editors.cbegin(); i != editors.cend(); ++i) {
        breakpoints[i.key()] = i.value()->breakpoints();
        conditions[i.key()] = i.value()->breakpointConditions();
    }
    Json files;
    for (auto i = breakpoints.cbegin(); i != breakpoints.cend(); ++i) {
        if (i->isEmpty())
            continue;
        List lines;
        for (int line : *i)
            lines.append(line);
        files[i.key()] = lines;
    }
    // Send the temporary stop to the runtime only. It must never change
    // the user's red marks or replace a condition on the same line.
    if (runToLine) {
        auto lines = files[runToFile].toArray();
        if (!lines.contains(runToLine))
            lines.append(runToLine);
        files[runToFile] = lines;
    }
    sendDebug({{"op", "update"}, {"files", files}});
}
void Workbench::runToCursor() {
    int line = editor() ? editor()->executableLine() : 0;
    if (!line) {
        showInfo("请将光标移至可执行的语句。");
        return;
    }
    require(!useCMake->isChecked() || cmake.config == "Debug", "请先在 CMake 构建设置中选择 Debug。");
    runToFile = currentFile();
    runToLine = line;
    try {
        debugCommand("run");
    } catch (...) {
        runToFile.clear();
        runToLine = 0;
        throw;
    }
    if (process.state() == QProcess::NotRunning) {
        runToFile.clear();
        runToLine = 0;
    }
}
void Workbench::debugCommand(const Str &command) {
    if (process.state() == QProcess::NotRunning) {
        if (command == "pause" || command == "out")
            return;
        debugMode = command;
        step(true, false);
        return;
    }
    if (!debugSocket || (!paused && command != "pause"))
        return;
    if (command == "pause") {
        sendDebug({{"op", command}});
        return;
    }
    debugMode = command;
    paused = false;
    calls->clear();
    variables->clear();
    updateWatches();
    for (auto page : editors)
        page->setExecutionLine(0);
    debugActions(false);
    statusBar()->showMessage("正在运行");
    updateBreakpoints();
    sendDebug({{"op", command}});
}
void Workbench::onDebugMessage() {
    while (debugSocket && debugSocket->canReadLine()) {
        auto message = QJsonDocument::fromJson(debugSocket->readLine()).object();
        const auto op = message["op"].toString();
        if (op == "hello") {
            updateBreakpoints();
            sendDebug({{"op", debugMode}});
            debugActions(false);
        } else if (op == "stop") {
            frames = message["frames"].toArray();
            sharedVariables = message["globals"].toArray();
            if (frames.isEmpty()) {
                sendDebug({{"op", "run"}});
                continue;
            }
            auto top = frames.first().toObject();
            bool reached = runToLine && top["line"].toInt() == runToLine && top["file"] == runToFile;
            if (!reached && debugMode == "run" && message["reason"] == "断点" && !checkCondition(top)) {
                sendDebug({{"op", "run"}});
                continue;
            }
            runToLine = 0;
            runToFile.clear();
            paused = true;
            {
                QSignalBlocker guard(calls);
                calls->clear();
                for (auto value : frames) {
                    auto frame = value.toObject();
                    auto file = frame["file"].toString();
                    int line = frame["line"].toInt();
                    auto page = editors.value(file);
                    auto entry = new QTreeWidgetItem(
                        calls, {frame["name"].toString(), frame["unit"].toString(), file,
                                Str::number(page ? page->displayedLine(line) : line)});
                    entry->setToolTip(3, Str("源码第 %1 行").arg(line));
                }
                calls->setCurrentItem(calls->topLevelItem(0));
            }
            debugActions(false);
            showFrame(0);
            int line = top["line"].toInt();
            if (auto page = editors.value(top["file"].toString()))
                line = page->displayedLine(line);
            auto note = Str("%1    %2    %3  第 %4 行")
                            .arg(reached ? Str("执行到光标处") : message["reason"].toString(),
                                 top["name"].toString(), top["file"].toString())
                            .arg(line);
            statusBar()->showMessage(note);
            log->appendPlainText(note);
            showBottom->setChecked(true);
            outputPane->show();
            if (bottom->currentIndex() < 2 || bottom->currentIndex() > 4)
                bottom->setCurrentWidget(variables);
        } else if (op == "input") {
            QInputDialog dialog(this);
            dialog.setWindowTitle("标准输入");
            dialog.setLabelText("请输入一行文本");
            dialog.setTextEchoMode(message["echo"].toBool() ? QLineEdit::Normal : QLineEdit::Password);
            dialog.setObjectName("consoleInput");
            connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &dialog,
                    &QDialog::reject);
            auto value = dialog.exec() ? dialog.textValue() : Str{};
            sendDebug({{"op", "input"}, {"value", value}});
        }
    }
}
void Workbench::showFrame(int index) {
    if (index < 0 || index >= frames.size())
        return;
    selectedFrame = index;
    auto frame = frames.at(index).toObject();
    auto file = frame["file"].toString();
    int line = frame["line"].toInt();
    if (project.editableSources().contains(file)) {
        activate(file, line);
        if (auto e = editors.value(file))
            calls->topLevelItem(index)->setText(3, Str::number(e->displayedLine(line)));
    }
    for (auto it = editors.cbegin(); it != editors.cend(); ++it)
        it.value()->setExecutionLine(it.key() == file ? line : 0);
    QSet<Str> expanded;
    for (QTreeWidgetItemIterator it(variables); *it; ++it)
        if ((*it)->isExpanded())
            expanded.insert(pathOf(*it));
    variables->clear();
    for (auto v : frame["locals"].toArray())
        fillValue(new QTreeWidgetItem(variables), v.toObject());
    for (auto v : sharedVariables) {
        auto value = v.toObject();
        auto owner = value["unit"].toString();
        if (!owner.isEmpty() && owner.compare(frame["unit"].toString(), Qt::CaseInsensitive))
            continue;
        fillValue(new QTreeWidgetItem(variables), value);
    }
    for (QTreeWidgetItemIterator it(variables); *it; ++it)
        if (expanded.contains(pathOf(*it)))
            (*it)->setExpanded(true);
    updateWatches();
}
void Workbench::addWatch(const Str &name) {
    if (name.isEmpty())
        return;
    {
        QSignalBlocker guard(watches);
        if (watches->findItems(name, Qt::MatchFixedString).isEmpty())
            new QTreeWidgetItem(watches, {name});
    }
    updateWatches();
    showBottom->setChecked(true);
    outputPane->show();
    bottom->setCurrentWidget(watches);
}
void Workbench::updateWatches() {
    QSignalBlocker guard(watches);
    QMap<Str, QTreeWidgetItem *> values;
    for (QTreeWidgetItemIterator it(variables); *it; ++it) {
        auto path = pathOf(*it).toCaseFolded();
        if (!values.contains(path))
            values[path] = *it;
    }
    QStringList expressions;
    for (int i = 0; i < watches->topLevelItemCount(); ++i) {
        auto expression = watches->topLevelItem(i)->text(0).trimmed();
        if (!expression.isEmpty() && !expressions.contains(expression, Qt::CaseInsensitive))
            expressions << expression;
    }
    watches->clear();
    expressions << Str{};
    for (auto expression : expressions) {
        auto item = new QTreeWidgetItem(watches, {expression});
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        if (expression.isEmpty()) {
            item->setToolTip(0, "双击输入变量名或数组下标");
            continue;
        }
        auto match = values.value(Str(expression).remove(' ').toCaseFolded());
        if (!match)
            item->setText(1, paused ? "当前范围内没有此变量" : "等待程序暂停");
        else {
            for (int i = 1; i < 4; ++i)
                item->setText(i, match->text(i));
            for (int i = 0; i < match->childCount(); ++i)
                item->addChild(match->child(i)->clone());
        }
    }
}
} // namespace e::ide
