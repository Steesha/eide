#include "suite.hpp"
#include "native_source.hpp"
#include "native_dispatch.hpp"
#include "edit_language.hpp"

namespace e::ide {
class UiTest::LibraryBrowser {
    QTemporaryDir temp;
    const Str app = temp.filePath("主程序.ecc");
    Workbench w;
    Editor *caller = nullptr;

    void openProgram(const Bytes &program) {
        saveFile(app, program);
        w.open(app, false);
        caller = w.editor();
    }

    QPoint locate(int line, const Str &word) {
        auto e = w.editor()->textEdit();
        auto b = e->document()->findBlockByNumber(line - 1);
        auto pos = b.text().indexOf(word);
        check(pos >= 0, "定位调用 " + word);
        QTextCursor c(b);
        c.setPosition(b.position() + pos + 1);
        e->setTextCursor(c);
        e->setFocus();
        flush();
        return e->cursorRect(c).center();
    }

    void ctrl(Qt::Key key) {
        QTest::keyClick(w.editor()->textEdit(), key, Qt::ControlModifier);
        flush();
    }

    void browseTree(const Str &owner, const Str &word, bool click = false) {
        auto tree = w.libraries;
        w.showLeft->setChecked(true);
        w.leftPane->show();
        w.left->setCurrentWidget(tree);
        QTreeWidgetItem *entry = nullptr;
        for (auto it = w.libraryCommands.cbegin(); it != w.libraryCommands.cend(); ++it)
            if (it->name == word && it->owner == owner) {
                entry = it.key();
                break;
            }
        check(entry && entry->toolTip(0).contains("Ctrl+B"), "支持库树里没有可定位的 " + word);
        tree->setCurrentItem(entry);
        for (auto item = entry->parent(); item; item = item->parent())
            item->setExpanded(true);
        tree->scrollToItem(entry);
        tree->setFocus();
        flush();
        if (click)
            QTest::mouseClick(tree->viewport(), Qt::LeftButton, Qt::ControlModifier,
                              tree->visualItemRect(entry).center());
        else
            QTest::keyClick(tree, Qt::Key_B, Qt::ControlModifier);
        flush();
        check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().contains(word),
              "从支持库树查看定义 " + word + " " + w.hint->toPlainText());
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从支持库树跳转后可返回工程");
    }

    int lineOf(const Str &needle) {
        const auto librarySource = w.editor()->source();
        const int pos = librarySource.indexOf(needle);
        check(pos >= 0, "支持库实现中找不到 " + needle);
        return librarySource.left(pos).count('\n') + 1;
    }

    Str category(const Str &word) {
        const auto items = w.libraries->findItems(word, Qt::MatchExactly | Qt::MatchRecursive);
        for (auto *entry : items)
            if (entry->parent() && w.libraryCommands.contains(entry))
                return entry->parent()->text(0);
        return Str{};
    }

    void customCommands() {
        check(temp.isValid(), "支持库源码测试目录");
        auto source = temp.filePath("运算.ecc");
        const Bytes original = ".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n返回 (库加一 (4))\n"
                               ".子程序 仅在工程\n无源码命令 ()\n已移动 ()\n已删除 ()\n";
        const Bytes body =
            ".版本 2\n.程序集 算术\n.子程序 库加一, 整数型, 公开\n.参数 参数值, 整数型\n"
            "返回 (库内辅助 (参数值))\n.子程序 库内辅助, 整数型\n.参数 数, 整数型\n返回 (数 ＋ 1)\n";
        saveFile(app, original);
        saveFile(source, body);
        Library lib;
        lib.name = "math";
        lib.caption = "计算示例库";
        lib.commands << "库加一" << "无源码命令" << "已移动" << "已删除";
        lib.signatures[0] = {"整数型", {"参数值 整数型"}};
        lib.signatures[1] = {"文本型", {"测试参数 整数型"}};
        lib.implementations[0] = {source, 3};
        lib.implementations[2] = {source, 6};
        lib.implementations[3] = {temp.filePath("丢失.ecc"), 3};
        w.open(app, false);
        w.symbols.reset(w.project, {lib});
        w.show();
        flush();
        QApplication::setActiveWindow(&w);
        caller = w.editor();
        auto initial = w.project;
        auto point = locate(4, "库加一");
        QTest::mouseDClick(caller->textEdit()->viewport(), Qt::LeftButton, Qt::ShiftModifier, point);
        flush();
        auto view = w.editor();
        auto banner = view->findChild<QLabel *>("librarySource");
        check(w.currentFile() == source && view != caller && view->textEdit()->isReadOnly() &&
                  view->textEdit()->textCursor().blockNumber() == 2 && banner &&
                  banner->text().contains("math") && banner->text().contains("只读") &&
                  w.procedures->currentText() == "库加一" && w.history.size() == 1,
              "Shift 双击打开只读支持库页，显示库名并定位到命令的声明行");
        locate(5, "库内辅助");
        w.quickHelp();
        check(w.hint->toPlainText().contains("库内辅助") && w.symbols.fileSymbols(source).isEmpty() &&
                  !w.activeSymbols().resolve(source, 5, "仅在工程", 4),
              "F1 和私有名称仅使用库内作用域");
        ctrl(Qt::Key_B);
        check(w.editor() == view && view->textEdit()->textCursor().blockNumber() == 5 &&
                  w.procedures->currentText() == "库内辅助" && w.history.size() == 2,
              "在库中继续跳到私有实现");
        view->execute(Editor::CompileLine);
        view->execute(Editor::DeleteLine);
        view->wrap("如果真");
        view->insertText("禁止改动");
        view->pasteText("不可粘贴");
        view->selectMethod("不能新建");
        view->appendText("不能追加");
        QTest::keyClick(view->textEdit(), Qt::Key_Tab);
        QTest::keyClick(view->textEdit(), Qt::Key_Return);
        QTest::keyClicks(view->textEdit(), "abc");
        ctrl(Qt::Key_J);
        check(w.editor() == view && view->currentWord() == "库内辅助" && view->source().toUtf8() == body,
              "库源码保留完整内容，Ctrl+J 返回库内调用处");
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "库加一" && w.history.isEmpty(),
              "再次 Ctrl+J 回到应用调用点");
        ctrl(Qt::Key_B);
        check(w.editor() == view && w.docs->count() == 2, "Ctrl+B 复用现有源码页");
        w.search = {"库内辅助", "不写入", true, true, true, 0};
        check(w.findAll() == 0 && w.findAll(true) == 0, "全局查找和替换不包含外部支持库");
        w.findNext();
        check(w.currentFile() == source && !view->textEdit()->textCursor().hasSelection(),
              "从库页执行全局寻找只查工程");
        w.search.all = false;
        check(w.findAll() == 2 && w.findAll(true) == 0, "库页可查找但不可替换");
        w.refreshIndex();
        w.sync();
        check(!w.modified && w.canSaveSingleSource() && w.project.files == initial.files &&
                  w.project.index == initial.index && w.editors.size() == 1 &&
                  w.symbols.fileSymbols(source).isEmpty() &&
                  w.program->findItems("库内辅助", Qt::MatchExactly | Qt::MatchRecursive).isEmpty(),
              "只读页不污染工程文件、索引和保存状态");
        w.removePage(w.docs->currentIndex());
        flush();
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "库加一" && w.history.isEmpty(),
              "关闭支持库页后仍能返回调用点");
        locate(6, "无源码命令");
        ctrl(Qt::Key_B);
        check(w.hint->toPlainText().contains("测试参数") && w.hint->toPlainText().contains("未提供") &&
                  w.editor() == caller && w.history.isEmpty(),
              "缺少源码时保留接口签名");
        locate(7, "已移动");
        ctrl(Qt::Key_B);
        check(w.hint->toPlainText().contains("刷新支持库") && w.editor() == caller && w.history.isEmpty(),
              "过期位置不跳到同一文件中错误的子程序");
        locate(8, "已删除");
        ctrl(Qt::Key_B);
        check(w.hint->toPlainText().contains("无法读取") && w.editor() == caller && w.history.isEmpty(),
              "实现文件缺失时不扰动历史");
        caller->appendText("' 本地修改\n");
        locate(4, "库加一");
        ctrl(Qt::Key_B);
        check(w.modified && w.editor() != caller && w.save(false) && readFile(source) == body &&
                  readFile(app).contains("本地修改") && w.canSaveSingleSource(),
              "库页激活时仍只保存所属工程");
        w.closeProject();
        flush();
        check(w.libraryPages.isEmpty() && w.libraryOrigins.isEmpty() && w.libraryProjects.isEmpty() &&
                  w.history.isEmpty() && !w.docs->count(),
              "关闭工程同步释放外部浏览状态");
    }

    void textEncoding() {
        openProgram(".版本 2\n.支持库 cncnv\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "调试输出 (内码转换 (“测试”, 0))\n返回 (0)\n");
        for (bool keyboard : {true, false}) {
            auto point = locate(5, "内码转换");
            if (keyboard)
                ctrl(Qt::Key_B);
            else
                QTest::mouseDClick(caller->textEdit()->viewport(), Qt::LeftButton, Qt::ShiftModifier,
                                   point);
            flush();
            auto text = w.editor()->textEdit();
            check(w.editor() != caller && text->isReadOnly() && QFileInfo(w.currentFile()).isAbsolute() &&
                      text->textCursor().block().text().startsWith(".子程序 内码转换,") &&
                      w.editor()->findChild<QLabel *>("librarySource")->text().contains("cncnv"),
                  "Ctrl+B 和 Shift 双击均可查看内置 cncnv 的真实实现");
            ctrl(Qt::Key_J);
            check(w.editor() == caller && caller->currentWord() == "内码转换" && !w.modified &&
                      w.canSaveSingleSource(),
                  "Ctrl+J 从内置支持库返回调用点");
        }
        openProgram(".版本 2\n.支持库 iconv\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "调试输出 (编码转换 (到字节集 (“跨平台”), #编码_GBK, #编码_UTF_8))\n返回 (0)\n");
        browseTree({}, "编码_UTF_8");
        locate(5, "编码_UTF_8");
        ctrl(Qt::Key_B);
        check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".常量 编码_UTF_8,"),
              "从调用参数跳转到支持库另一个文件中公开的常量 " + w.hint->toPlainText());
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从常量返回原参数");
        locate(5, "编码转换");
        ctrl(Qt::Key_B);
        auto wrapper = w.editor();
        check(wrapper != caller && wrapper->textEdit()->isReadOnly() &&
                  wrapper->textEdit()->textCursor().block().text().startsWith(".子程序 编码转换,"),
              "内置 iconv 指向 .ecc 的公开实现");
        locate(lineOf("句柄 ＝ 编码转换_打开"), "编码转换_打开");
        ctrl(Qt::Key_B);
        check(w.editor() == wrapper &&
                  wrapper->textEdit()->textCursor().block().text().startsWith(".子程序 编码转换_打开,"),
              "继续查看同一库里调用的另一个实现");
        auto platformLine = lineOf("返回 (系统创建编码转换");
        auto where = locate(platformLine, "系统创建编码转换");
        QTest::mouseDClick(wrapper->textEdit()->viewport(), Qt::LeftButton, Qt::ShiftModifier, where);
        flush();
        auto nativeView = w.editor();
        check(nativeView && nativeView != wrapper && w.currentFile().endsWith("encoding.cpp") &&
                  nativeView->textEdit()->isReadOnly() && nativeView->currentIndex() == 1 &&
                  nativeView->textEdit()->textCursor().block().text().contains("e_transcode_open(") &&
                  !w.sourceView->isEnabled(),
              "从易语言命令查看对应平台 C++ 实现，定位到函数并禁止写入");
        ctrl(Qt::Key_J);
        check(w.editor() == wrapper && wrapper->textEdit()->textCursor().blockNumber() + 1 == platformLine,
              "从平台实现返回 .ecc 调用点");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "编码转换" && !w.modified,
              "沿库内调用链退回工程且未改动");
    }

    void libraryTypes() {
        openProgram(".版本 2\n.支持库 EXMLParser\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 树, XML树\n返回 (取字节集长度 (树.取XML数据 ()))\n");
        locate(6, "取XML数据");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("EXMLParser/取值.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 XML树_取XML数据,"),
            "XML树的成员命令应定位到易语言源码");
        locate(lineOf("数据 ＝ XML_生成文档"), "XML_生成文档");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("EXMLParser/文档.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 XML_生成文档,"),
              "XML树两种导出方式共用文档格式处理");
        locate(lineOf("返回 (平台XML序列化"), "平台XML序列化");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("/xml.cpp") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_xml_data("),
              "从 XML 源码跳转到平台序列化函数");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "取XML数据" && !w.modified,
              "从 XML 库逐层返回原调用");
        openProgram(".版本 2\n.支持库 EDataStructure\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 堆, 栈\n.局部变量 队, 队列\n.局部变量 数据, 节点\n"
                    "堆.弹出 (数据)\n队.弹出 (数据)\n返回 (0)\n");
        for (int line : {8, 9}) {
            locate(line, "弹出");
            ctrl(Qt::Key_B);
            auto text = w.editor()->textEdit();
            check(w.currentFile().endsWith("EDataStructure/栈和队列.ecc") && text->isReadOnly() &&
                      text->textCursor().block().text().startsWith(line == 8 ? ".子程序 栈_弹出,"
                                                                             : ".子程序 队列_弹出,"),
                  "栈和队列的同名成员命令应定位到各自的易语言实现");
            ctrl(Qt::Key_J);
            check(w.editor() == caller && caller->currentWord() == "弹出" && !w.modified,
                  "从数据结构库返回原调用");
        }
        openProgram(".版本 2\n.支持库 eCalc\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 运算, 矩阵运算\n.局部变量 输入, 双精度小数型, , \"2,3\"\n"
                    "返回 (取数组成员数 (运算.矩阵转置 (输入)))\n");
        locate(7, "矩阵转置");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("eCalc/矩阵.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(
                      ".子程序 矩阵运算_矩阵转置,"),
              "矩阵的数组返回方法可定位到易语言实现");
        locate(lineOf(".如果真 (矩阵_有效 (实数矩阵)"), "矩阵_有效");
        ctrl(Qt::Key_B);
        check(w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 矩阵_有效,"),
              "可继续查看矩阵的维度检查");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "矩阵转置" && !w.modified,
              "从矩阵操作返回原调用");
    }

    void platformLibraries() {
        openProgram(".版本 2\n.支持库 console\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 屏, 控制台对象\n屏.输出 (, , , , , “示例”)\n返回 (0)\n");
        locate(6, "输出");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("console/控制台.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 控制台对象_输出,"),
            "控制台输出可查看默认颜色和坐标规则");
        locate(lineOf("返回 (平台终端写出"), "平台终端写出");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("/console.cpp") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_terminal_output("),
              "从控制台源库定位到终端写入");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从终端写入返回调用位置");
        openProgram(".版本 2\n.支持库 shell\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "进度复制文件 (“目录”, “名称甲”, “名称乙”)\n返回 (0)\n");
        check(category("创建快捷方式") == "快捷方式操作" && category("进度复制文件") == "文件操作" &&
                  category("取特定目录") == "杂类",
              "支持库树按原版分组显示 shell 的全局命令");
        locate(5, "进度复制文件");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("shell/文件与目录.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 进度复制文件,"),
              "文件操作跳转至支持库源码");
        locate(lineOf("平台传送文件 (目的目录, 源文件, 假)"), "平台传送文件");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/desktop.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_desktop_transfer("),
              "复制和移动共用文件操作实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从文件操作返回工程");
        openProgram(".版本 2\n.支持库 EInterProcess\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 收件, 邮槽服务器\n.局部变量 发件, 邮槽客户机\n"
                    "收件.创建 (“测试”)\n发件.创建 (“.”, “测试”)\n返回 (0)\n");
        for (int line : {7, 8}) {
            locate(line, "创建");
            ctrl(Qt::Key_B);
            const Str type = line == 7 ? "邮槽服务器" : "邮槽客户机";
            check(w.currentFile().endsWith("EInterProcess/邮槽.ecc") &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + type +
                                                                                     "_创建,"),
                  "同名的隐藏构造方法不能抢占公开的 " + type + ".创建");
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从邮槽方法返回调用处");
        }
        openProgram(".版本 2\n.支持库 EThread\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "启动线程 (＆工作)\n返回 (0)\n.子程序 工作\n");
        locate(5, "启动线程");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("EThread/线程与许可.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 启动线程,"),
              "跳转到启动线程的源码");
        locate(lineOf("返回 (平台启动线程 (欲执行的子程序, 参数数据, ))"), "平台启动线程");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/threads.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_thread_start("),
              "跳转到线程注册与自动回收实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从线程实现返回调用处");
    }

    void graphicsAndCompression() {
        openProgram(".版本 2\n.支持库 CnCalendar\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "返回 (取农历年总天数 (2024))\n");
        check(category("取农历年总天数") == "农历日期处理", "混合支持库保留日期命令分类");
        locate(5, "取农历年总天数");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("CnCalendar/农历换算.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 取农历年总天数,"),
              "从混合控件库跳转到农历年天数的计算");
        locate(lineOf("闰月 ＝ 取农历闰月"), "取农历闰月");
        ctrl(Qt::Key_B);
        locate(lineOf("返回 (平台取农历闰月"), "平台取农历闰月");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/calendar.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_lunar_leap("),
              "通过农历库内部方法定位到平台历表");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从农历库返回调用处");
        openProgram(".版本 2\n.支持库 Figures\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 画面, 图形操作接口\n画面.置边线 (, 0)\n返回 (0)\n");
        locate(6, "置边线");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("Figures/位置和线条.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(
                      ".子程序 图形操作接口_置边线,"),
              "从图形方法进入易语言实现");
        locate(lineOf("返回 (平台图形置边线"), "平台图形置边线");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/figures.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_figure_set_line("),
              "图形操作接口继续跳转到绘制属性更新");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从图形实现返回调用处");
        openProgram(".版本 2\n.支持库 dp1\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "返回 (取字节集长度 (压缩数据 ({1,2})))\n");
        check(category("压缩数据") == "数据压缩解压" && category("取数据摘要") == "数据完整性校验",
              "数据操作的原版命令分类");
        locate(5, "压缩数据");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("dp1/数据处理.ecc") &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 压缩数据,"),
              "从压缩命令跳转到原版包头和长度处理");
        locate(lineOf("压缩块 ＝ 平台压缩ZLIB"), "平台压缩ZLIB");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/data.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_zlib_compress("),
              "跳转到原生数据压缩实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从压缩实现返回调用处");
        openProgram(".版本 2\n.支持库 spec\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "取文本_属性设置 (, , , “@”)\n调试输出 (取文本 (“@s”, 1))\n返回 (0)\n");
        locate(5, "取文本_属性设置");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("spec/延迟和文本.ecc") &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 取文本_属性设置,"),
            "跳转到替换符的默认值处理");
        ctrl(Qt::Key_J);
        locate(6, "取文本");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/special.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_spec_text("),
              "跳到变参格式化实现");
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从格式化实现返回调用处");
    }

    void widgetEvents() {
        openProgram(".版本 2\n.支持库 EVectorAFrame\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 按钮图元, 矢量按钮\n.局部变量 图元, 矢量图形\n"
                    "按钮图元.置可视 (假)\n图元.置可视 (, 假)\n返回 (0)\n");
        for (int line : {7, 8}) {
            locate(line, "置可视");
            ctrl(Qt::Key_B);
            check(
                w.currentFile().endsWith("EVectorAFrame/元件属性.ecc") &&
                    w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 精灵_置可视,"),
                "矢量按钮和图形按原版共享编号跳到相同的实现");
            locate(lineOf("返回 (平台矢量元件置可视"), "平台矢量元件置可视");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("libs/vectorframe.cpp") &&
                      w.editor()->textEdit()->textCursor().block().text().contains("e_vec_set_visible("),
                  "共享元件方法继续跳转到原生实现");
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从矢量元件实现返回调用处");
        }
        openProgram(".版本 2\n.支持库 eOALib\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 页面, 页面接口\n.局部变量 图元, 对象接口\n"
                    "页面.取大小 ()\n图元.取大小 (“矩形”)\n返回 (0)\n");
        for (int line : {7, 8}) {
            const Str type = line == 7 ? "页面" : "对象";
            locate(line, "取大小");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith(line == 7 ? "eOALib/页面设置.ecc" : "eOALib/对象操作.ecc") &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + type +
                                                                                     "接口_取大小,"),
                  "根据办公接口区分大小查询");
            auto name = "平台办公" + type + "取大小";
            locate(lineOf(name), name);
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("libs/oa.cpp") &&
                      w.editor()->textEdit()->textCursor().block().text().contains(line == 7 ? "e_oa_27("
                                                                                             : "e_oa_74("),
                  "办公方法按接口跳转到本机实现");
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从办公组件返回调用处");
        }
        openProgram(".版本 2\n.支持库 iext2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 图片组, 字节集\n删除图片组图片 (图片组, 0)\n返回 (0)\n");
        check(category("删除图片组图片") == "图片组处理" && category("RTF到纯文本") == "文档格式转换",
              "扩展界面库二保留两种全局命令分类");
        locate(6, "删除图片组图片");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("iext2/图片组.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 删除图片组图片,"),
              "从图片组操作进入默认参数处理");
        locate(lineOf("返回 (平台删除图片组图片"), "平台删除图片组图片");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/images.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_image_group_remove("),
              "定位图片组删除操作的平台实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从图片组实现返回调用处");
    }

    void databaseFields() {
        openProgram(".版本 2\n.支持库 mysql\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "到尾行 (0)\n返回 (0)\n");
        locate(5, "到尾行");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("mysql/记录集.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 到尾行,"),
              "跳转到 MySQL 尾行定位");
        locate(lineOf("返回 (到指定行 (记录集句柄, 取记录集行数"), "到指定行");
        ctrl(Qt::Key_B);
        check(w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 到指定行,"),
              "在 MySQL 内跳转到共用定位方法");
        locate(lineOf("返回 (平台MySQL到指定行"), "平台MySQL到指定行");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/mysql.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_mysql_seek("),
              "继续进入 MySQL 平台实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从 MySQL 返回调用处");
        for (const auto &name : {Str("sqlite3"), Str("SqliteDB")}) {
            saveFile(app, (".版本 2\n.支持库 " + name +
                           "\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                           ".局部变量 结果, Sqlite记录集\n返回 (结果.读字段整数值 (2))\n")
                              .toUtf8());
            w.open(app, false);
            caller = w.editor();
            locate(6, "读字段整数值");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("sqlite3/记录集.ecc") && w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(
                          ".子程序 Sqlite记录集_读字段整数值,"),
                  name + " 共用的记录集实现应可定位 " + w.hint->toPlainText());
            locate(lineOf("执行结果 ＝ Sqlite记录集_读取"), "Sqlite记录集_读取");
            ctrl(Qt::Key_B);
            check(w.editor()->textEdit()->textCursor().block().text().startsWith(
                      ".子程序 Sqlite记录集_读取,"),
                  "进入共用的字段值转换");
            locate(lineOf("返回 (平台Sqlite记录集读字段值"), "平台Sqlite记录集读字段值");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("/sqlite.cpp") &&
                      w.editor()->textEdit()->textCursor().block().text().contains("e_sqlite_read("),
                  "进入 SQLite 平台实现");
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            check(w.editor() == caller && caller->currentWord() == "读字段整数值" && !w.modified,
                  name + " 从共用源码返回调用位置");
        }
    }

    void objectsAndRecords() {
        openProgram(".版本 2\n.支持库 commobj\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 字串, 快速文本对象\n.局部变量 数据, 快速字节集对象\n"
                    "字串.添加 (“文字”, 1)\n数据.添加 ({1, 2}, 3)\n返回 (0)\n");
        for (int line : {7, 8}) {
            locate(line, "添加");
            ctrl(Qt::Key_B);
            const Str kind = line == 7 ? "快速文本" : "快速字节集";
            check(w.currentFile().endsWith("commobj/" + kind + ".ecc") &&
                      w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + kind +
                                                                                     "对象_添加,"),
                  "通用对象同名的添加命令按实例类型定位");
            locate(lineOf("返回 (平台" + kind + "写入 (实例, 欲添加的数据"), "平台" + kind + "写入");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("/commobj.cpp") &&
                      w.editor()->textEdit()->textCursor().block().text().contains("e_rapid_series("),
                  "两种对象的写入命令可继续查看共用实现");
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从通用对象返回调用位置");
        }
        saveFile(
            app,
            ".版本 2\n.支持库 BmpOperate\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
            ".局部变量 图, 位图\n图.转换位深度 (32)\n位图_转换位深度 (0, 图.取位图数据 (), 32)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        for (int line : {6, 7}) {
            locate(line, "转换位深度");
            ctrl(Qt::Key_B);
            auto method = line == 6 ? ".子程序 位图对象_转换位深度," : ".子程序 位图_转换位深度,";
            check(w.currentFile().endsWith("BmpOperate/图像转换.ecc") &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(method),
                  "位图成员与直接转换字节集的命令应分别定位");
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从位图转换返回调用位置");
        }
        openProgram(".版本 2\n.支持库 iext3\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 菜, 卷帘式菜单\n.局部变量 页, 高级选择夹\n"
                    "菜.加入菜单 (“文件”)\n页.加入子夹 (“编辑”)\n返回 (0)\n");
        for (int line : {7, 8}) {
            auto word = line == 7 ? "加入菜单" : "加入子夹";
            auto point = locate(line, word);
            if (line == 7)
                QTest::mouseDClick(caller->textEdit()->viewport(), Qt::LeftButton, Qt::ShiftModifier,
                                   point);
            else
                ctrl(Qt::Key_B);
            flush();
            auto text = w.editor()->textEdit();
            check(w.editor() != caller && text->isReadOnly() &&
                      w.currentFile().endsWith(line == 7 ? "accordion.cpp" : "advancedtabs.cpp") &&
                      text->textCursor().block().text().trimmed().startsWith(line == 7 ? "case 1:"
                                                                                       : "case 31:"),
                  "按实际控件命令定位分派分支 " + Str(word) + " " + w.hint->toPlainText());
            ctrl(Qt::Key_J);
            check(w.editor() == caller && caller->currentWord() == word && !w.modified,
                  "从控件实现退回调用点 " + Str(word));
        }
        auto network = Symbol::command(nativeLibrary("WNet"), 9, "局域网操作");
        check(network.description().contains("本机实现仅支持 Windows") &&
                  network.currentHelp.contains("本机实现仅支持 Windows"),
              "完整帮助与活动参数说明都能看到命令平台");
        auto control = nativeLibrary("iext3");
        auto definition = nativeDefinition(control, 1);
        check(!definition.file.isEmpty() &&
                  !nativeDefinitionMatches(definition.file, {}, definition.symbol, definition.line),
              "过期的控件分派位置不应被信任");
        auto mismatch = control;
        mismatch.signatures[1].result = "无效类型";
        check(nativeDefinition(mismatch, 1).file.isEmpty(), "同名命令返回值不同不能跳转到另一版实现");
        mismatch = control;
        mismatch.guid.clear();
        check(nativeDefinition(mismatch, 1).file.isEmpty(), "未知库标识不能定位本机实现");
        control.commands[1] = "另一条命令";
        check(nativeDefinition(control, 1).file.isEmpty(), "控件快照不能通过相同编号跳入其他命令");
        openProgram(".版本 2\n.支持库 Exmlrpc\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 服务端, 远程服务\n.局部变量 客户端, 请求客户端\n"
                    "服务端.取消息类型 (1)\n客户端.取消息类型 (1)\n返回 (0)\n");
        for (int line : {7, 8}) {
            locate(line, "取消息类型");
            ctrl(Qt::Key_B);
            auto name = line == 7 ? "服务_取消息类型" : "客户端_取消息类型";
            check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " +
                                                                                     Str(name) + ","),
                  "同名成员命令按实例类型跳转到包装方法 " + Str(name) + " " + w.hint->toPlainText());
            ctrl(Qt::Key_J);
            check(w.editor() == caller && caller->currentWord() == "取消息类型", "返回成员命令调用");
        }

        openProgram(".版本 2\n.支持库 ogrelib\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 光, 灯光\n光.漫射光颜色.红色 ＝ 1\n返回 (0)\n");
        for (auto word : QStringList{"灯光", "漫射光颜色", "红色"}) {
            auto record = word == "灯光";
            locate(record ? 5 : 6, word);
            ctrl(Qt::Key_B);
            check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(
                          (record ? ".数据类型 " : ".成员 ") + word + ","),
                  "从变量声明或嵌套访问查看公开记录 " + word + " " + w.hint->toPlainText());
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从记录定义返回调用位置");
        }

        browseTree({}, "灯光", true);
        browseTree("灯光", "漫射光颜色");
    }

    void builtins() {
        openProgram(".版本 2\n.支持库 internet\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                    "调试输出 (取文本长度 (“甲”))\nHTTP读文件 (“”)\n返回 (0)\n");
        locate(5, "取文本长度");
        ctrl(Qt::Key_B);
        auto builtIn = w.editor();
        check(builtIn != caller && builtIn->textEdit()->isReadOnly() &&
                  w.currentFile().endsWith("ir/builtin_text.cpp") &&
                  builtIn->textEdit()->textCursor().block().text().contains("取文本长度"),
              "内建命令定位编译分支 " + w.hint->toPlainText());
        check(nativeReference(w.currentFile(), "#include \"builtins.hpp\"", 12)
                  .file.endsWith("/ir/builtins.hpp"),
              "内置命令可以访问同目录的声明");
        auto namePoint = locate(lineOf("runtime(\"e_len\""), "e_len");
        QTest::mouseDClick(builtIn->textEdit()->viewport(), Qt::LeftButton, Qt::ShiftModifier, namePoint);
        flush();
        check(w.currentFile().endsWith("runtime/strings.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_len("),
              "从 LLVM 生成代码继续查看运行库实现 " + w.hint->toPlainText());
        check(nativeReference(w.currentFile(), "#include \"runtime/internal.hpp\"", 14)
                      .file.endsWith("/runtime/internal.hpp") &&
                  nativeReference(w.currentFile(), "#include \"rt_array.hpp\"", 14)
                      .file.endsWith("/rt_array.hpp"),
              "运行库可以访问随工具链提供的公共头文件和模块头文件");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "取文本长度", "从原生实现返回内建命令");
        locate(6, "HTTP读文件");
        ctrl(Qt::Key_B);
        locate(lineOf("返回 (平台HTTP读取"), "平台HTTP读取");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("internet.cpp"), "互联网支持库源文件能查看平台实现");
        auto helperLine = lineOf("readHttp(bytes(");
        locate(helperLine, "readHttp");
        ctrl(Qt::Key_B);
        check(w.editor()->textEdit()->textCursor().block().text().startsWith("QByteArray readHttp("),
              "从命令入口定位到当前文件内的辅助函数");
        check(nativeReference(w.currentFile(), "// readHttp()", 5).file.isEmpty() &&
                  nativeReference(w.currentFile(), "x.readHttp()", 5).file.isEmpty() &&
                  nativeReference(w.currentFile(), "\"readHttp()\"", 5).file.isEmpty(),
              "注释、对象方法和字符串不应跳到同名函数");
        ctrl(Qt::Key_J);
        check(w.editor()->textEdit()->textCursor().blockNumber() + 1 == helperLine,
              "从辅助函数返回同文件调用位置");
        auto runtimeFile = w.currentFile();
        auto headerLine = lineOf("http::get(");
        locate(headerLine, "get(");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("platform/http.hpp") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().contains("*get("),
              "跨文件跳转到所含头文件的命名空间函数 " + w.hint->toPlainText());
        check(nativeReference(runtimeFile, "mystery::get(manager,url)", 12).file.isEmpty() &&
                  nativeReference(runtimeFile, "#include \"../legacy.hpp\"", 14).file.isEmpty() &&
                  nativeReference(runtimeFile, "#include \"../libs/edb_adtg.hpp\"", 22).file.isEmpty(),
              "无法从任意命名空间或未包含的头文件跳转");
        ctrl(Qt::Key_J);
        check(w.currentFile() == runtimeFile &&
                  w.editor()->textEdit()->textCursor().blockNumber() + 1 == headerLine,
              "从头文件回到所在行");
        locate(lineOf("#include \"http.hpp\""), "http.hpp");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("platform/http.hpp") &&
                  w.editor()->textEdit()->textCursor().blockNumber() == 0,
              "通过包含指令查看同版本运行库头文件");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "跨语言导航不更改工程");
    }

    void overloads() {
        openProgram(".版本 2\n.支持库 eDB\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n"
                    ".局部变量 数据, 记录集\n数据.保存到ADTG (“示例.adtg”)\n返回 (0)\n");
        locate(6, "保存到ADTG");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("eDB/记录集.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 记录集_保存到ADTG"),
            "数据库先打开同版本易语言实现 " + w.hint->toPlainText());
        locate(lineOf("平台记录集保存到ADTG"), "平台记录集保存到ADTG");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/edb.cpp"),
              "从数据库命令跳转到实际原生入口 " + w.hint->toPlainText());
        locate(lineOf("adtg::save("), "save(");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/edb_adtg.hpp") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith("bool save("),
              "从数据库入口继续查看行集编码实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "保存到ADTG" && !w.modified,
              "从行集编码实现返回工程");
        saveFile(
            app,
            ".版本 2\n.支持库 eAPI\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n"
            ".局部变量 格式化文本, 文本型\n.局部变量 取显示模式列表, 整数型\n"
            "格式化文本 ＝ 格式化文本 （“%d”, 7）\n取显示模式列表 ＝ 取显示模式列表 ()[1].宽度\n返回 (取显示模式列表)\n");
        w.open(app, false);
        caller = w.editor();
        locate(7, "格式化文本");
        ctrl(Qt::Key_B);
        check(w.editor() == caller && caller->textEdit()->textCursor().blockNumber() == 4,
              "左值定位同名局部变量");
        ctrl(Qt::Key_J);
        {
            const auto file = w.currentFile();
            auto edit = caller->textEdit();
            auto atCall = [&](int line, const Str &name, int offset) {
                auto block = edit->document()->findBlockByNumber(line - 1);
                auto pos = block.text().lastIndexOf(name);
                check(pos >= 0, "定位同名调用 " + name);
                QTextCursor c(block);
                c.setPosition(block.position() + pos + offset);
                edit->setTextCursor(c);
                edit->setFocus();
                flush();
            };
            auto args = EditLanguage{&w.symbols, file, 7}.arguments("格式化文本 （“%d”, 7）");
            check(args.size() == 2 && args.first().name == "格式", "展开参数使用同名命令签名");
            check(w.symbols.lookup(file, 7, "格式化文", 4, true).entries.value(0).category == "局部变量" &&
                      w.symbols.lookup(file, 7, "格式化文 （", 4, true).entries.value(0).callable,
                  "普通输入优先补全变量，括号之前优先补全命令");
            atCall(7, "格式化文本", 2);
            ctrl(Qt::Key_B);
            check(w.editor() != caller &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 格式化文本,"),
                  "全角括号右值定位同名支持库命令");
            ctrl(Qt::Key_J);
            atCall(8, "取显示模式列表", 2);
            ctrl(Qt::Key_B);
            check(w.editor() != caller && w.editor()->textEdit()->textCursor().block().text().startsWith(
                                              ".子程序 取显示模式列表,"),
                  "数组下标前的同名支持库调用");
            ctrl(Qt::Key_J);
            locate(8, "宽度");
            ctrl(Qt::Key_B);
            check(w.editor() != caller &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".成员 宽度,"),
                  "从同名调用的数组结果跳到成员");
            ctrl(Qt::Key_J);
            auto original = caller->source();
            auto popup = edit->findChild<QTreeWidget *>("completion");
            for (auto key : {Qt::Key_Tab, Qt::Key_Return}) {
                const Str name = key == Qt::Key_Tab ? "格式化文本" : "取显示模式列表";
                atCall(key == Qt::Key_Tab ? 7 : 8, name, name.size());
                QTest::keyClick(edit, Qt::Key_Backspace);
                caller->complete();
                flush();
                check(popup && popup->isVisible() && popup->currentItem() &&
                          popup->currentItem()->text(0) == name,
                      "保留已有括号时补全命令前缀 " + name);
                QTest::keyClick(edit, key);
                flush();
                check(caller->source() == original, "Tab 和回车不重复插入调用括号 " + name);
            }
            check(w.canSaveSingleSource() && w.save(false), "保存同名命令测试程序");
        }
    }

    void sourceDependencies() {
        w.open("examples/源码支持库/示例.eproj", false);
        caller = w.editor();
        auto exampleLine = lineOf("编码为UTF8行 (");
        locate(exampleLine, "编码为UTF8行");
        ctrl(Qt::Key_B);
        auto encoding = w.editor();
        check(encoding != caller && w.currentFile().endsWith("可移植文本/编码.ecc") &&
                  encoding->textEdit()->isReadOnly(),
              "示例工程定位第三方库的公开命令 " + w.hint->toPlainText());
        auto call = lineOf("系统编码文本 (");
        locate(call, "统一行尾");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("可移植文本/行尾.ecc") &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 统一行尾,"),
              "示例库跨文件定位未公开的辅助方法");
        ctrl(Qt::Key_J);
        locate(call, "系统编码文本");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("platform/text.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_os_encode("),
              "第三方源码支持库可查看共享平台层实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->textEdit()->textCursor().blockNumber() == exampleLine - 1 &&
                  caller->currentWord() == "编码为UTF8行" && !w.modified,
              "逐层回到示例程序调用点");
        auto base = Project::createSupport("基础库");
        base.files[base.paths("源码").first()] =
            ".版本 2\n.支持库 cncnv\n.程序集 基础\n"
            ".子程序 下层方法, 文本型, 公开\n返回 (内码转换 (“示例”, 0))\n";
        base.write(temp.filePath("基础 库/基础库.eproj"));
        auto upper = Project::createSupport("包装库");
        upper.index["源码支持库"] = List{"../基础 库/基础库.eproj"};
        upper.index["宏定义"] = Json{{"LIB_API", 1}};
        upper.files[upper.paths("源码").first()] =
            ".版本 2\n.程序集 包装\n#ifdef LIB_API\n"
            ".子程序 库入口, 文本型, 公开\n返回 (内部辅助 ())\n#endif\n";
        upper.add("源码", "辅助/代码.ecc",
                  ".版本 2\n.程序集 实现\n#ifdef LIB_API\n"
                  ".子程序 内部辅助, 文本型\n返回 (下层方法 ())\n#endif\n");
        auto upperFile = temp.filePath("包装/包装库.eproj");
        upper.write(upperFile);
        auto client = Project::create("示例", false);
        client.index["源码支持库"] = List{"../包装/包装库.eproj"};
        client.files[client.paths("源码").first()] =
            ".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n"
            "调试输出 (库入口 ())\n返回 (0)\n";
        auto clientFile = temp.filePath("示例/示例.eproj");
        client.write(clientFile);
        w.open(clientFile, false);
        caller = w.editor();
        const QStringList chain{"库入口", "内部辅助", "下层方法", "内码转换"};
        for (int i = 0; i < chain.size(); ++i) {
            auto word = chain.at(i);
            locate(i == 0 ? 4 : 5, word);
            ctrl(Qt::Key_B);
            check(w.editor() != caller && w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + word +
                                                                                     ",") &&
                      w.history.size() == i + 1 && w.libraryPages.size() == i + 1,
                  "按各支持库的宏、工程文件和 SDK 逐级导航到 " + word + " " + w.hint->toPlainText());
        }
        w.removePage(2);
        flush(); // Reopen the private helper from history.
        for (int i = chain.size() - 1; i >= 0; --i) {
            ctrl(Qt::Key_J);
            check(w.editor()->currentWord() == chain.at(i) && w.history.size() == i,
                  "按原位置逐级返回 " + chain.at(i));
        }
        check(w.editor() == caller && !w.modified &&
                  !w.symbols.resolve(w.currentFile(), 4, "内部辅助", 4) &&
                  !w.symbols.resolve(w.currentFile(), 4, "下层方法", 4),
              "嵌套浏览不向应用暴露私有实现或传递依赖");
        auto outside = temp.filePath("未登记.ecc");
        saveFile(outside, upper.files[upper.paths("源码").first()]);
        auto stale = w.symbols.resolve(w.currentFile(), 4, "库入口", 3);
        check(stale && QFileInfo(stale->sourceProject) == QFileInfo(upperFile), "公开命令携带所属工程路径");
        stale->file = outside;
        w.navigate(*stale);
        check(w.editor() == caller && w.history.isEmpty() && w.hint->toPlainText().contains("未登记"),
              "拒绝打开支持库工程之外的文件，保留原调用位置");
        locate(4, "库入口");
        ctrl(Qt::Key_B);
        auto opened = w.editor();
        auto refresh = opened->findChild<QToolButton *>("reloadLibrarySource");
        auto refreshMenu = w.findChild<QAction *>("refreshSupport");
        check(refresh && refreshMenu && opened != caller, "引用的源码页提供刷新支持库按钮");
        const auto visibleFile = w.currentFile();
        const auto current = opened->source();
        auto changed = current;
        changed.prepend("' 第一版更新\r\n");
        saveFile(visibleFile, changed.toUtf8());
        refresh->click();
        flush();
        check(w.currentFile() == visibleFile && w.editor() == opened && opened->textEdit()->isReadOnly() &&
                  opened->source().startsWith("' 第一版更新\n") && !w.modified &&
                  opened->textEdit()->textCursor().block().text().contains("子程序 库入口"),
              "重载支持库时应保持只读和阅读位置");
        locate(6, "内部辅助");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("辅助/代码.ecc"), "更新后新行号能定位到私有成员");
        saveFile(visibleFile, current.toUtf8());
        refreshMenu->trigger();
        flush();
        ctrl(Qt::Key_J);
        check(w.editor() == opened && opened->currentWord() == "内部辅助" && opened->source() == current,
              "返回栈中的调用点随库文件增删行移动");
        auto label = opened->findChild<QLabel *>("librarySource");
        const auto moved = visibleFile + ".ecc";
        check(QFile::rename(visibleFile, moved), "临时挪开测试用库文件");
        refresh->click();
        flush();
        check(label && label->text().contains("上次读取") && opened->source() == current && !w.modified &&
                  opened->textEdit()->isReadOnly(),
              "刷新失败不丢掉打开的支持库源码");
        check(QFile::rename(moved, visibleFile), "恢复测试用库文件");
        auto updated = current;
        updated.replace("返回 (内部辅助 ())", "返回 (“更新” ＋ 内部辅助 ())");
        saveFile(visibleFile, updated.toUtf8());
        refresh->click();
        flush();
        check(!label->text().contains("上次读取") && opened->source() == updated,
              "库文件恢复后能够重新加载");
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "库入口" && w.history.isEmpty() &&
                  !w.modified,
              "刷新库不改变应用的返回历史或保存状态");
        w.closeProject();
    }

    void ambiguousNames() {
        // Two unrelated SDKs share short record, field, constant and resource
        // names. Only unqualified names should depend on the import order.
        for (auto id : {Str("甲"), Str("乙")}) {
            auto lib = Project::createSupport(id + "库");
            lib.files[lib.paths("源码").first()] =
                Str(".版本 2\n.程序集 实现\n.子程序 取" + id +
                    "数据, 外层, 公开\n"
                    ".局部变量 值, 外层\n返回 (值)\n.子程序 取" +
                    id +
                    "资源, 整数型, 公开\n返回 (取字节集长度 (#图标))\n"
                    ".子程序 同名方法, " +
                    (id == "甲" ? "整数型, 公开\n返回 (41)\n" : "文本型, 公开\n返回 (“乙”)\n"))
                    .toUtf8();
            lib.add("源码", "类型.ecc",
                    Str(".版本 2\n.数据类型 外层, 公开\n.成员 内部, 内层\n.数据类型 内层, 公开\n"
                        ".成员 数值, 整数型\n.成员 " +
                        id + "专属, 整数型\n.常量 库编号, " + (id == "甲" ? "41" : "42") +
                        ", 公开\n"
                        ".常量 " +
                        (id == "甲" ? "Index, 31" : "index, 32") + ", 公开\n")
                        .toUtf8());
            lib.add("源码", "资源.ecc", ".版本 2\n.图片 图标, “资源/图标.bmp”\n");
            lib.add("资源", "资源/图标.bmp",
                    Bytes::fromHex("424d3a000000000000003600000028000000010000000100000001001800"
                                   "00000000040000000000000000000000000000000000000000ff0000"));
            lib.write(temp.filePath(id + "/库.eproj"));
        }
        auto dual = Project::create("多库", false);
        dual.files[dual.paths("源码").first()] =
            ".版本 2\n.程序集 应用\n.子程序 _启动子程序, 整数型\n"
            ".局部变量 例, 乙库.外层\n.局部变量 短, 外层\n例 ＝ 取乙数据 ()\n"
            "调试输出 (例.内部.数值, 取乙数据 ().内部.乙专属, 短.内部.数值)\n"
            "调试输出 (取甲资源 (), 取乙资源 (), 到大写 (同名方法 ()))\n返回 (#库编号)\n";
        for (auto first : {Str("甲"), Str("乙")}) {
            Str last = first == "甲" ? "乙" : "甲";
            dual.index["源码支持库"] = List{"../" + first + "/库.eproj", "../" + last + "/库.eproj"};
            auto path = temp.filePath("多库/调用.eproj");
            dual.write(path, true);
            w.open(path, false);
            caller = w.editor();
            auto file = w.currentFile();
            auto symbol = [&](const Str &s) {
                return w.symbols.lookup(file, 7, s, s.size(), true, true).entries.value(0);
            };
            check(symbol("短.内部.数值").library == first + "库" &&
                      symbol("短.内部." + last + "专属").name.isEmpty() &&
                      symbol(".局部变量 短, 外层").description().contains("同名类型"),
                  "短类型按首个引用解析，不合并同名库字段");
            check(symbol("取乙数据 ().内部").library == "乙库" &&
                      symbol("取乙数据 ().内部.甲专属").name.isEmpty(),
                  "调用结果保留返回类型所属库");
            locate(7, "数值");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("乙/类型.ecc"), "限定类型的嵌套成员保留库名");
            ctrl(Qt::Key_J);
            locate(9, "库编号");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith(last + "/类型.ecc") &&
                      symbol("#库编号").description().contains("同名常量"),
                  "同名库常量按最后一次引用解析");
            check(symbol("#Index").library == "甲库" && symbol("#index").library == "乙库" &&
                      symbol("#INDEX").library == last + "库",
                  "常量优先精确匹配大小写，未命中时按引用次序回退");
            ctrl(Qt::Key_J);
            locate(8, "同名方法");
            ctrl(Qt::Key_B);
            auto chosen = symbol("同名方法");
            check(w.currentFile() == chosen.file && chosen.library == first + "库" &&
                      chosen.description().contains("同名命令"),
                  "外层期望的参数类型不改变重名命令的引用顺序");
            ctrl(Qt::Key_J);
            for (const auto &id : {first, last}) {
                locate(8, "取" + id + "资源");
                ctrl(Qt::Key_B);
                locate(7, "图标");
                ctrl(Qt::Key_B);
                check(w.currentFile().endsWith(id + "/资源.ecc"), "库内资源使用所属工程的声明");
                ctrl(Qt::Key_J);
                ctrl(Qt::Key_J);
            }
            check(w.editor() == caller && w.history.isEmpty() && !w.modified, "多个支持库间跳转不修改工程");
            w.closeProject();
        }
    }

public:
    void run() {
        customCommands();
        textEncoding();
        libraryTypes();
        platformLibraries();
        graphicsAndCompression();
        widgetEvents();
        databaseFields();
        objectsAndRecords();
        builtins();
        overloads();
        sourceDependencies();
        ambiguousNames();
    }
};

void UiTest::libraryNavigation() {
    LibraryBrowser browser;
    browser.run();
}
} // namespace e::ide
