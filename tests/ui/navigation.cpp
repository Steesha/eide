#include "suite.hpp"
#include "native_source.hpp"
#include "native_dispatch.hpp"

namespace e::ide {
void UiTest::builtinNavigation() {
    const auto compact = commandBranches(R"cpp(void Generator::controlFlow(){
if(tag=="如果"||tag=="如果真"){if(tag=="嵌套"){}}
})cpp");
    const auto wrapped = commandBranches(R"cpp(void Generator::controlFlow() {
  // if (tag == "注释") {
  if (tag == "如果" ||
      tag == "如果真") {
    if (tag == "嵌套") {}
  }
})cpp");
    check(compact.size() == 2 && wrapped.size() == 2 && compact.at(0).line == 2 &&
              wrapped.at(1).line == 3 && compact.at(0).command == wrapped.at(0).command &&
              wrapped.at(1).command == "如果真",
          "原生跳转按条件和作用域定位，忽略缩进与换行");
    const auto handlers = commandBranches(R"cpp(
std::optional<V> BuiltinCall::lowerText() const {
    if (name == "取文本长度") { if (name == "嵌套") {} }
}
V BuiltinCall::arg(int i) const { if (name == "辅助函数") {} }
)cpp");
    check(handlers.size() == 1 && handlers.first().command == "取文本长度",
          "只索引内置命令处理函数的外层条件");
    QHash<Str, Str> files;
    auto verify = [&](const Library &lib, int op) {
        auto target = nativeDefinition(lib, op);
        const auto label = lib.name + "." + lib.commands.value(op);
        check(!target.file.isEmpty() && target.line > 0, "没有找到原生入口 " + label);
        if (!files.contains(target.file))
            files.insert(target.file, utf8(readFile(target.file)));
        check(nativeDefinitionMatches(target.file, files.value(target.file), target.symbol, target.line),
              "定位行与当前实现不匹配 " + label);
        return target;
    };
    // Require every direct binding of this build, including *either*
    // the JDK implementation or the no-JDK diagnostic entry points.
    for (const auto &name : nativeLibraryNames()) {
        auto lib = nativeLibrary(name);
        if (!lib.sourceProject.isEmpty())
            continue;
        for (auto entry = lib.nativeSymbols.cbegin(); entry != lib.nativeSymbols.cend(); ++entry) {
            if (lib.unavailableCommands.contains(entry.key()))
                continue;
            auto target = verify(lib, entry.key());
            check(target.symbol == *entry, "跳转到了不同的运行时符号 " + *entry);
        }
    }
    auto os = nativeLibrary("ePlatform");
    auto decode = verify(os, 2);
    auto gb = nativeReference(decode.file, "        e::gb18030::decode(codec,bytes(data))", 21);
    check(gb.file.endsWith("/gb18030.hpp") && gb.symbol.endsWith("::decode") &&
              nativeDefinitionMatches(gb.file, utf8(readFile(gb.file)), gb.symbol, gb.line),
          "系统解码文本可继续跳转到四字节字符处理的实现");
    auto java = verify(os, 800);
    check(java.file.endsWith("/java.cpp") || java.file.endsWith("/java_unavailable.cpp"),
          "Java 只索引所编译的后端");
    auto link = verify(os, 177);
    auto helper = nativeReference(link.file, "    return shortcut(path,target,arguments);", 14);
    check(helper.file == link.file && helper.symbol.endsWith("::shortcut") &&
              nativeDefinitionMatches(link.file, files.value(link.file), helper.symbol, helper.line),
          "多行参数的辅助函数定位首行");
    for (auto name : {"iext", "iext2", "iext3", "iext5", "script", "CnCalendar", "EChartBar", "eGrid",
                      "jedi", "vclbase", "CodeStyleEdit", "EVectorAFrame", "Figures", "eOALib"}) {
        auto lib = nativeLibrary(name);
        for (auto methods : lib.members)
            for (int op : methods)
                if (!lib.commands.value(op).isEmpty() && lib.commands.value(op) != "???" &&
                    !lib.unavailableCommands.contains(op)) {
                    if (lib.implementations.contains(op))
                        check(lib.implementations.value(op).file.endsWith(".ecc") &&
                                  nativeDefinition(lib, op).file.isEmpty(),
                              "源码方法优先跳转到易语言实现 " + lib.name + "." + lib.commands.at(op));
                    else
                        verify(lib, op);
                }
    }
    auto spec = nativeLibrary("spec");
    check(verify(spec, 4).symbol == "e_spec_text" && verify(spec, 5).symbol == "e_trace_break" &&
              verify(spec, 12).symbol == "e_spec_text" && nativeDefinition(spec, 13).file.isEmpty(),
          "特殊功能库变参命令跳到运行库，属性设置跳到易语言实现");
    auto shadow = spec;
    shadow.implementations[4] = {"其他目录/例子.ecc", 1, {}};
    check(nativeDefinition(shadow, 4).file.isEmpty(), "不能以同名命令冒充编译器内建实现");
    auto lunar = nativeLibrary("CnCalendar");
    check(verify(lunar, 31).symbol == "e_calendar_cmd" && nativeDefinition(lunar, 3).file.isEmpty(),
          "日期控件仍指向原生实现，日期算法使用易语言源码");
    auto altered = lunar;
    altered.signatures[31].args[0] = "错误参数 文本型";
    check(nativeDefinition(altered, 31).file.isEmpty(), "参数不符时不能冒用同编号的控件实现");
    altered = lunar;
    altered.sourceProject += ".other";
    check(nativeDefinition(altered, 31).file.isEmpty(), "外部同名工程不能冒用内置控件实现");
    auto core = Library::load({}, "krnln");
    for (int op = 0; op <= 13; ++op)
        check(verify(core, op).file.endsWith("/flow.cpp"), "控制语句应定位到 LLVM 控制流实现");
    for (int op : {186, 187, 188, 189, 190, 422, 423, 424, 425, 426, 427})
        check(verify(core, op).file.endsWith("/preferences.cpp"), "两代应用配置命令都应定位到程序设置实现");
    check(verify(core, 434).symbol == "e_host_name", "取主机名应跳到本机运行库实现");
    check(verify(core, 455).symbol == "e_window_snapshot" && verify(core, 647).symbol == "e_open_files",
          "窗口快照和多文件选择应定位到各自的运行库实现");
    for (int op : {608, 609, 610, 611, 612, 613, 614, 615, 617, 618, 619, 627, 628})
        check(verify(core, op).file.endsWith("/variants.cpp"),
              "变体型方法应跳到对应实现，避开同名全局命令");
    for (int op : {22,  26,  84,  97,  123, 126, 178, 184, 195, 572, 638, 639, 640, 641, 667,
                   668, 670, 671, 676, 677, 679, 680, 681, 682, 683, 684, 685, 686, 687})
        check(verify(core, op).file.contains("/ir/builtin_"), "共享命令表应定位到真实的编译分支");
    check(verify(core, 241).line == verify(core, 259).line &&
              verify(core, 241).line == verify(core, 271).line,
          "组合框、列表框和选择列表框共用相同操作");
    auto canvas = verify(core, 284), printer = verify(core, 313);
    check(canvas.file.endsWith("/canvas.cpp") && printer.file.endsWith("/printer.cpp"),
          "画板和打印机中同名方法应分别定位到自己的实现");

    // Three receivers share the spelling 按下. Check the editor's choice
    // of branch, not just the presence of an anchor in the source index.
    auto p = Project::create("控件命令导航", false);
    auto file = p.paths("源码").first();
    p.files[file] = R"ecc(.版本 2
.支持库 jedi
.支持库 vclbase
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 文件框, 文件名编辑框
.局部变量 目录框, 目录编辑框
.局部变量 按钮框, 带按钮编辑框
.局部变量 面板, VCL面板
.局部变量 列表, VCL高级组合框
文件框.按下 ()
目录框.按下 ()
按钮框.按下 ()
面板.设置提示 (“提示”)
列表.修改项目 (0, “甲”)
返回 (0)
)ecc";
    auto load = [](const Str &name) {
        auto sdk = "installed/e/lib/" + name + ".fne";
        return QFileInfo::exists(sdk) ? Library::fromFile(sdk) : nativeLibrary(name);
    };
    auto jedi = load("jedi"), vcl = load("vclbase");
    Workbench w;
    w.setProject(p, {});
    w.symbols.reset(w.project, {jedi, vcl});
    w.show();
    flush();
    QApplication::setActiveWindow(&w);
    auto caller = w.editor();
    int line = 10;
    for (int op : {3, 4, 8, 0, 7}) {
        const auto &lib = line < 13 ? jedi : vcl;
        auto target = verify(lib, op);
        auto text = caller->textEdit();
        auto block = text->document()->findBlockByNumber(line++);
        auto word = lib.commands.value(op);
        auto at = block.text().indexOf(word);
        check(at >= 0, "定位控件命令 " + word);
        QTextCursor cursor(block);
        cursor.setPosition(block.position() + at + 1);
        text->setTextCursor(cursor);
        text->setFocus();
        flush();
        QTest::keyClick(text, Qt::Key_B, Qt::ControlModifier);
        flush();
        check(w.currentFile() == target.file && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().blockNumber() + 1 == target.line,
              "跳转到控件自己的实现 " + block.text() + " " + w.hint->toPlainText());
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_J, Qt::ControlModifier);
        flush();
        check(w.editor() == caller && caller->currentWord() == word && !w.modified,
              "从控件命令返回当前调用 " + word);
    }
    w.hide();
}

void UiTest::sourceModuleNavigation() {
    QTemporaryDir temp;
    auto mod = Project::createModule("公用库"), app = Project::create("调用", false);
    auto entry = temp.filePath("应用/调用.eproj"), child = temp.filePath("基础/公用库.eproj");
    const auto member = mod.editableSources().first();
    mod.files[member] = R"ecc(.版本 2
.程序集 库
#ifdef WIN32
.子程序 读取结果, 整数型, 公开
返回 (32)
#else
.子程序 读取结果, 整数型, 公开
返回 (64)
#endif
)ecc";
    mod.write(child);
    auto file = app.editableSources().first();
    app.files[file] = R"ecc(.版本 2
.程序集 应用
.子程序 _启动子程序, 整数型
#ifdef WIN32
返回 (读取结果 ())
#else
返回 (0)
#endif
)ecc";
    app.index["模块"] = List{"../基础/公用库.eproj"};
    app.index["编译目标"] = "win32";
    app.write(entry);
    Workbench w;
    w.open(entry, false);
    w.show();
    flush();
    QApplication::setActiveWindow(&w);
    auto caller = w.editor();
    auto initial = caller->source();
    auto select = w.findChild<QAction *>("buildTarget-win32");
    if (select)
        check(select->isChecked(), "打开工程应显示默认编译目标");
    flush();
    check(!w.symbols.excluded(file, 5) && w.symbols.excluded(file, 7) &&
              w.dependencies.selectedTarget == "Windows-x86" && !w.modified,
          "默认目标同时作用于本工程与子工程的条件分支");
    auto edit = caller->textEdit();
    auto b = edit->document()->findBlockByNumber(4);
    QTextCursor c(b);
    c.setPosition(b.position() + b.text().indexOf("读取结果") + 1);
    edit->setTextCursor(c);
    edit->setFocus();
    flush();
    QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::ShiftModifier, edit->cursorRect(c).center());
    flush();
    check(w.currentFile() == QDir(QFileInfo(child).canonicalPath()).absoluteFilePath(member) &&
              w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
              w.editor()->textEdit()->textCursor().blockNumber() == 3,
          "Shift+双击进入当前目标的模块源码实现 " + w.hint->toPlainText());
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_J, Qt::ControlModifier);
    flush();
    check(w.editor() == caller && caller->source() == initial && !w.modified,
          "子工程返回保持调用位置及原稿");
    if (select) {
        w.findChild<QAction *>("buildTarget-host")->trigger();
        flush();
        check(w.symbols.excluded(file, 5) && !w.symbols.excluded(file, 7) && !w.modified,
              "切回本机后更新条件行");
        w.findChild<QAction *>("setProjectTarget")->trigger();
        check(w.modified && w.save(false) && Project::read(entry).index["编译目标"] == "host",
              "明确选择工程默认目标才写入工程");
        w.findChild<QAction *>("clearProjectTarget")->trigger();
        check(w.modified && w.save(false) && !Project::read(entry).index.contains("编译目标"),
              "清除默认编译目标");
    }
    auto rescan = [&] {
        w.dirty();
        w.reindex.stop();
        QMetaObject::invokeMethod(&w.reindex, "timeout", Qt::DirectConnection);
        check(w.dependencyScan.valid(), "编辑后的依赖检查应在后台运行");
    };
    auto finishScan = [&] {
        QElapsedTimer timer;
        timer.start();
        while (w.dependencyScan.valid() && timer.elapsed() < 5000)
            QTest::qWait(10);
        check(!w.dependencyScan.valid() && !w.scanPending, "后台依赖检查未返回");
    };
    auto suggested = [&](const Str &name) {
        auto result = w.symbols.lookup(file, 3, name, name.size(), true);
        for (const auto &item : result.entries)
            if (item.name == name)
                return true;
        return false;
    };
    check(suggested("读取结果"), "引用的源码模块参与补全");
    rescan();
    mod.files[member].replace("读取结果", "读取新结果");
    mod.write(child, true);
    rescan();
    check(w.scanPending, "扫描期间的编辑应排队，不能并发创建更多索引任务");
    finishScan();
    check(suggested("读取新结果") && !suggested("读取结果"), "新扫描覆盖旧结果并刷新子工程接口");
    w.project.index["模块"] = List{"丢失.eproj"};
    rescan();
    finishScan();
    check(w.dependencies.problems().join(" ").contains("丢失.eproj") && !suggested("读取新结果"),
          "后台检查刷新模块状态并移除已丢失模块的补全");
    rescan();
    w.setProject(Project::create("新工程", false), {});
    finishScan();
    check(w.dependencies.problems().isEmpty() && w.dependencies.modules.isEmpty() && !w.modified,
          "关闭旧工程后忽略迟到的依赖结果");
}

void UiTest::supportProject() {
    BuildDirectory temp;
    check(temp.isValid(), "支持库工程临时目录");
    Workbench w;
    w.show();
    flush();
    bool chosen = false;
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto types = dialog->findChild<QListWidget *>("projectTypes");
        auto name = dialog->findChild<QLineEdit *>("projectName");
        auto items = types ? types->findItems("支持库", Qt::MatchExactly) : QList<QListWidgetItem *>{};
        if (name && items.size() == 1) {
            types->setCurrentItem(items.first());
            name->setText("数值");
            chosen = true;
        }
        dialog->accept();
    });
    w.newProject();
    flush();
    check(chosen && isSupport(w.project) && w.project.index["库版本"] == "1.0" && w.editor() &&
              w.editor()->source().contains("整数型, 公开") &&
              !w.editor()->source().contains("_启动子程序") && !w.runAction->isEnabled() &&
              !w.stepIntoAction->isEnabled() && !w.stepOverAction->isEnabled() &&
              !w.runToAction->isEnabled() && !w.findChild<QAction *>("cmakeRun")->isEnabled() &&
              !w.findChild<QAction *>("insertWindow")->isEnabled() &&
              !w.findChild<QAction *>("exportOriginal")->isEnabled(),
          "支持库模板提供公开命令，禁止作为程序运行、插入窗口或导出原格式");

    auto saveAs = [&](const Str &dir, const Str &name) {
        check(QDir().mkpath(dir), "创建另存目录");
        QTimer prompts;
        int steps = 0;
        QObject::connect(&prompts, &QTimer::timeout, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (steps == 0 && qobject_cast<QFileDialog *>(dialog)) {
                auto file = static_cast<QFileDialog *>(dialog);
                file->setDirectory(dir);
                ++steps;
                dialog->accept();
            } else if (auto input = qobject_cast<QInputDialog *>(dialog)) {
                input->setTextValue(name);
                ++steps;
                dialog->accept();
            } else
                dialog->reject();
        });
        prompts.start(30);
        bool saved = w.save(true);
        prompts.stop();
        check(saved && steps == 2 &&
                  QFileInfo(w.path) == QFileInfo(dir + "/" + name + "/" + name + ".eproj"),
              "另存工程 " + name);
        return w.path;
    };
    auto source = saveAs(temp.filePath("共享 库"), "数值");
    check(isSupport(Project::read(source)), "保存后保留支持库类型");
    auto finish = [&] {
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 30000)
            QTest::qWait(15);
        auto text = w.log->toPlainText();
        check(!w.stopAction->isEnabled() && text.contains("退出码 0"), "支持库工程编译\n" + text);
        return text;
    };
    w.checkAction->trigger();
    finish();
    bool format = false;
    auto pick = [&](const Str &file, bool object = false) {
        format = false;
        QTimer::singleShot(30, &w, [&, file, object] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (auto picker = qobject_cast<QFileDialog *>(dialog)) {
                format = object ? QFileInfo(picker->selectedFiles().value(0)).suffix() ==
                                      QFileInfo(file).suffix()
                                : picker->selectedNameFilter().contains("*.eproj") &&
                                      !picker->selectedNameFilter().contains("*.fne");
                picker->setDirectory(QFileInfo(file).absolutePath());
                picker->selectFile(file);
                if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                    edit->setText(file);
                dialog->accept();
            } else
                dialog->reject();
        });
    };
#ifdef Q_OS_WIN
    auto object = temp.filePath("数值.obj");
#else
    auto object = temp.filePath("数值.o");
#endif
    pick(object, true);
    w.buildAction->trigger();
    finish();
    check(format && QFileInfo(object).size() > 0 && !w.runAction->isEnabled(),
          "直接编译支持库生成本机目标文件");

    auto lib = Project::read(source);
    lib.index["宏定义"] = Json{{"LIB_ONLY", 1}};
    auto implementation = lib.paths("源码").first();
    lib.files[implementation]
        .replace(".子程序", "#ifdef LIB_ONLY\n#ifndef APP_ONLY\n.子程序")
        .append("#endif\n#endif\n");
    lib.write(source, true);
    auto client = Project::create("引用示例", false);
    client.index["宏定义"] = Json{{"APP_ONLY", 1}};
    client.files[client.paths("源码").first()].replace("返回 (0)", "调试输出 (命令1 () ＋ 42)\n返回 (0)");
    auto entry = temp.filePath("程序/引用示例.eproj");
    client.write(entry);
    w.open(entry);
    check(w.runAction->isEnabled() && w.findChild<QAction *>("insertWindow")->isEnabled() &&
              w.findChild<QAction *>("exportOriginal")->isEnabled(),
          "切回普通程序恢复操作");
    auto action = w.findChild<QAction *>("importSourceLibrary");
    pick(source);
    action->trigger();
    flush();
    auto references = [&] {
        return w.project.index.value("源码支持库").toArray();
    };
    auto match = Qt::MatchRecursive | Qt::MatchExactly;
    auto items = w.program->findItems("数值 （源码）", match);
    check(format && w.modified && references().size() == 1 && items.size() == 1 &&
              w.libraries->findItems("命令1", match).size() == 1 && w.dependencies.problems().isEmpty(),
          "从插入菜单引用源码支持库，工程和支持库树显示引用及公开命令");
    auto copy = saveAs(temp.filePath("另存/新目录"), "程序副本");
    w.open(copy);
    flush();
    auto location = [&] {
        return QFileInfo(QDir(w.project.root), references().at(0).toString());
    };
    check(!w.modified && location() == QFileInfo(source) &&
              QDir::isRelativePath(references().at(0).toString()) && w.dependencies.problems().isEmpty(),
          "另存工程后以新目录为基准定位源码支持库");
    auto caller = w.editor();
    auto cursor = caller->textEdit()->document()->find("命令1");
    cursor.setPosition(cursor.selectionStart() + 1);
    caller->textEdit()->setTextCursor(cursor);
    QApplication::setActiveWindow(&w);
    caller->textEdit()->setFocus();
    flush();
    QTest::keyClick(caller->textEdit(), Qt::Key_B, Qt::ControlModifier);
    flush();
    check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
              QFileInfo(w.currentFile()) == QFileInfo(QDir(lib.root), implementation) &&
              w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 命令1"),
          "用户支持库源码按库自身宏定义解析，并跳转至公开命令的声明");
    QTest::keyClick(w.editor()->textEdit(), Qt::Key_J, Qt::ControlModifier);
    flush();
    check(w.editor() == caller && !w.modified, "从用户源码支持库返回，不影响工程状态");
    pick(source);
    action->trigger();
    flush();
    check(!w.modified && references().size() == 1, "重复引用同一支持库不置脏");
    w.runAction->trigger();
    check(finish().contains("42"), "IDE 直接编译程序可调用外部源码支持库");

    auto broken = Project::read(copy);
    broken.index["源码支持库"] = List{"../未定位/数值.eproj"};
    broken.write(copy, true);
    bool details = false;
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        auto table = dialog->findChild<QTreeWidget *>("references");
        auto info = dialog->findChild<QPlainTextEdit *>("dependencyDetails");
        auto locate = dialog->findChild<QPushButton *>("locate");
        details = table && table->currentItem() && table->currentItem()->text(1) == "源码支持库" && info &&
                  !info->toPlainText().contains("FNE") && info->toPlainText().contains(".eproj");
        if (locate && locate->isEnabled()) {
            pick(source);
            locate->click();
        }
        dialog->accept();
    });
    w.open(copy);
    flush();
    check(details && format && w.modified && location() == QFileInfo(source) &&
              w.dependencies.problems().isEmpty() && w.save(false),
          "缺失源码支持库通过 .eproj 选择器定位和保存");
    for (bool accept : {false, true}) {
        bool removed = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto table = dialog->findChild<QTreeWidget *>("references");
            auto remove = dialog->findChild<QPushButton *>("removeDependency");
            if (table && table->currentItem() && table->currentItem()->text(0) == "数值" && remove &&
                remove->isEnabled()) {
                remove->click();
                removed = table->findItems("数值", match).isEmpty();
            }
            if (accept)
                dialog->accept();
            else
                dialog->reject();
        });
        items = w.program->findItems("数值 （源码）", match);
        check(items.size() == 1, "工程树保留源码支持库引用");
        w.program->itemActivated(items.first(), 0);
        flush();
        check(removed && w.modified == accept && references().isEmpty() == accept &&
                  QFileInfo(source).isFile() && w.libraries->findItems("命令1", match).isEmpty() == accept,
              "移除支持库只修改引用，可取消修改");
    }
    QTimer::singleShot(0, &w, [&] {
        auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog)
            return;
        if (auto add = dialog->findChild<QPushButton *>("addSourceLibrary")) {
            pick(source);
            add->click();
        }
        dialog->accept();
    });
    check(w.manageDependencies() && references().size() == 1 && location() == QFileInfo(source) &&
              w.save(false),
          "依赖管理可重新添加源码支持库");
    w.close();
}
} // namespace e::ide
