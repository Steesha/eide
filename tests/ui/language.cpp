#include "suite.hpp"
#include "native_source.hpp"
#include "native_dispatch.hpp"
#include "edit_language.hpp"

namespace e::ide {
void UiTest::inputLanguage(const CompletionIndex &symbols, const Str &file) {
    auto query = [&](const Str &s) {
        return symbols.lookup(file, 4, s, s.size(), true);
    };
    auto controls = query("bq");
    auto member = query("bq1.");
    check(controls.entries.value(0).name == "并且" && controls.entries.value(1).name == "标签1",
          "首拼精确命令和组件前缀排序");
    check(member.entries.size() > 8 && member.entries.first().name == "左边" &&
              query("bq1.bt").entries.value(0).name == "标题" &&
              query("bq1.bj").entries.value(0).name == "标记",
          "缩写接收者和成员、属性顺序");
    check(query("jia").entries.value(0).name == "假" && query("xxk(").signature.contains("提示信息"),
          "全拼逻辑值和缩写调用签名");
    EditLanguage lang{&symbols, file, 4};
    auto expect = [&](const Str &s, const Str &desired) {
        auto f = lang.format(s);
        check(f.error.isEmpty() && f.text == desired, "语句 " + s + " 得到 " + f.text + " " + f.error);
    };
    expect("bq1.bt = \"1\"", "标签1.标题 ＝ “1”");
    expect("bq1.ks=jia", "标签1.可视 ＝ 假");
    expect("标q1.标ti=\"x\"", "标签1.标题 ＝ “x”");
    expect("jia", "假");
    expect("biaoqian1.biaoti=dwb(12+5*2)", "标签1.标题 ＝ 到文本 (12 ＋ 5 × 2)");
    expect("bq1.bt=\"bq1.bt=jia\" ' bq1.ks=jia", "标签1.标题 ＝ “bq1.bt=jia”  ' bq1.ks=jia");
    expect("xxk", "信息框 (, 0, , )");
    expect("xxk(bq1.bt)", "信息框 (标签1.标题, 0, , )");
    expect("rgz(bq1.ks=zhen)", ".如果真 (标签1.可视 ＝ 真)");
    expect("jcxhs(5,)", ".计次循环首 (5, )");
    expect("pd", ".判断开始 ()");
    expect("bq1.bt=scwhy(bjk1.nr)", "标签1.标题 ＝ 生成问候语 (编辑框1.内容)");
    expect("for", ".变量循环首 (1, , 1, )");
    expect("while", ".判断循环首 ()");
    expect("scope", ".作用域");
    expect("RAII(End())", ".自动释放 (结束 ())");
    expect("#if defined(WIN32)", "#if defined(WIN32)");
    expect("counter", ".计次循环首 (, )");
    expect("DoWhile", ".循环判断首 ()");
    expect("if", ".如果真 ()");
    expect("ife", ".如果 ()");
    expect("switch", ".判断开始 ()");
    expect("continue", "到循环尾 ()");
    expect("break", "跳出循环 ()");
    expect("End", "结束 ()");
    expect("WHILE(true)", ".判断循环首 (真)");
    expect("for(,10,,i)", ".变量循环首 (1, 10, 1, i)");
    expect("return(len(\"hello\"))", "返回 (取文本长度 (“hello”))");
    expect("bq1.caption=str(abs(-2))", "标签1.标题 ＝ 到文本 (取绝对值 (－2))");
    expect("bq1.BackColor=#white", "标签1.背景颜色 ＝ #白色");
    expect("MsgBox(\"for while\") ' counter", "信息框 (“for while”, 0, , )  ' counter");
    expect("bjk1.SetFocus", "编辑框1.获取焦点 ()");
    check(query("whil").entries.value(0).name == "判断循环首" &&
              query("bq1.cap").entries.value(0).name == "标题",
          "首拼模式下也有英文前缀候选");
    auto names = symbols;
    names.update(
        file,
        ".程序集 窗口程序集1\n.子程序 自定义\n.局部变量 counter, 整数型\n.局部变量 length, 整数型\n.子程序 MsgBox\n");
    EditLanguage custom{&names, file, 4};
    check(custom.format("counter=length").text == "counter ＝ length" &&
              custom.format("MsgBox()").text == "MsgBox ()",
          "不覆盖同名局部变量和子程序");
    auto configured = symbols;
    configured.settings.mode = EditorSettings::English;
    EditLanguage english{&configured, file, 4};
    check(english.format("msgbox(STR(1+2))").text == "信息框 (到文本 (1 ＋ 2), 0, , )" &&
              english.format("false").text == "假" && english.format("jia").text == "jia",
          "英文命令及逻辑值");
    configured.settings.mode = EditorSettings::DoublePinyin;
    check(english.format("jw").text == "假", "双拼逻辑值 " + english.format("jw").text);
    configured.settings.mode = EditorSettings::Pinyin;
    configured.settings.phrases = QStringList{"遍历次数", "遍历位置"};
    auto name = Str(".局部变量 blcs");
    check(configured.lookup(file, 4, name, name.size()).entries.value(0).name == "遍历次数", "新名称词组");
    auto a = lang.arguments("标签1.标题 ＝ “1”");
    check(a.size() == 2 && a[0].name == "被赋值的变量或变量数组" && a[0].begin == 0 && a[0].end == 6 &&
              a[1].begin == 9 && a[1].end == 12,
          "赋值参数位置和名称");
    Str compare = "通过 ＝ 计数 ≥ 3 且 有效 ＝ 真";
    auto pair = lang.arguments(compare);
    check(pair.size() == 2 &&
              compare.mid(pair[1].begin, pair[1].end - pair[1].begin) == "计数 ≥ 3 且 有效 ＝ 真" &&
              lang.format(compare).text == "通过 ＝ (计数 ≥ 3 且 有效 ＝ 真)",
          "展开及格式化保留赋值右侧的逻辑比较");
    Str nested = "信息框 (到文本 (1 ＋ 2), 0, , )";
    auto b = lang.arguments(nested);
    check(b.size() == 4 && b[0].name == "提示信息" && b[1].name == "按钮" && b[2].begin == b[2].end &&
              nested.mid(b[0].begin, b[0].end - b[0].begin) == "到文本 (1 ＋ 2)" &&
              b[3].begin == nested.size() - 1,
          "嵌套调用和空参数范围");
}

void UiTest::inheritedCompletion() {
    Project p, module;
    const Str file = "本地.ecc";
    p.add("源码", file, R"ecc(.程序集 入口
.子程序 Read, 整数型
.子程序 加入成员
.子程序 外部
.局部变量 x, cHiLd

.类 Child, mID
.子程序 内部
.局部变量 x, CHILD

)ecc");
    p.add("源码", "基类.ecc", R"ecc(.类 Base, moduleBASE
.子程序 Read, 整数型, 公开
.参数 来源, 文本型
.子程序 Show, , 公开
.类 Mid, bAse
.类变量 aj_基类字段, 整数型
.子程序 SHOW, , 重写
.类 后代, child
.类 封闭, , 公开　FINAL
.数据类型 记录
)ecc");
    module.add("源码", "接口.ecc", ".类 ModuleBase, , 公开\n.子程序 模块方法, , 公开\n");
    Library core;
    coreSymbols(core);
    core.name = "krnln";
    CompletionIndex index;
    index.reset(p, {core});
    index.addModule(module, "外部.ec");
    auto query = [&](const Str &s, int line = 6, bool definition = false) {
        return index.lookup(file, line, s, s.size(), true, definition);
    };
    auto external = query("x.READ", 6, true).entries.value(0);
    auto internal = query("read", 10, true).entries.value(0);
    check(external.file == "基类.ecc" && external.line == 2 && internal.owner == "Base" &&
              query("READ (", 10).signature.contains("来源"),
          "大小写混用的跨文件继承、跳转和签名优先于同名全局函数");
    auto fromModule = query("x.模块方法").entries.value(0);
    check(fromModule.imported && fromModule.owner == "ModuleBase" && fromModule.unit == "外部.ec",
          "从模块公开类继承方法");
    check(query("x.show", 6, true).entries.isEmpty() && query("x.show").entries.isEmpty() &&
              query("x.show", 10, true).entries.isEmpty() &&
              query("show", 10, true).entries.value(0).owner == "Mid",
          "非公开重写只能在类内隐式调用，并遮蔽祖先的同名公开方法");
    check(query("aj_基类字段", 10, true).entries.isEmpty() &&
              query("x.aj_基类字段", 10, true).entries.isEmpty(),
          "派生类的名称和成员补全不显示基类变量");
    QSet<Str> bases;
    for (const auto &entry : query(".类 CHILD, ", 7).entries)
        bases << entry.name;
    check(bases == QSet<Str>{"Base", "Mid", "ModuleBase"}, "基类栏排除自身、后代、终结类和非类类型");
    check(query("加入成员").entries.value(0).category == "子程序" &&
              query("KRNLN.jrcy").entries.value(0).name == "加入成员" &&
              EditLanguage{&index, file, 6}.format("krnln.jrcy").text == "krnln.加入成员 (, )" &&
              query("krnln.加入成员 (").signature.contains("欲加入成员的数组变量"),
          "系统核心支持库限定名、首拼和签名");
    index.update(file, ".程序集 入口\n.子程序 外部\n.局部变量 KrNlN, base\n");
    check(query("krnln.read").entries.value(0).owner == "Base" && query("krnln.加入成员").entries.isEmpty(),
          "同名变量优先于核心库限定名");
}

void UiTest::languageExtensions() {
    QTemporaryDir temp;
    check(temp.isValid(), "宏与类的临时工程");
    auto entry = temp.filePath("编程.eproj");
    auto p = Project::create("编程", false);
    const auto file = p.editableSources().first();
    const Str original = R"ecc(.版本 2
.程序集 运行
#define 数值 3
.子程序 _启动子程序, 整数型
#ifdef WIN32
返回 (32)
#elif WIN64
返回 (64)
#else
返回 (数值)
#endif
#if 0
.类 不可见类
.支持库 无此库
#endif
.类 初代
.子程序 过滤, 整数型, 公开
.参数 a, 整数型
返回 (a)
.类 父类, 初代, 公开
.构造

.析构

.子程序 获取, 文本型, 公开
.参数 名字, 文本型, 参考 可空, 示例  ' 备注
.参数 项目, 整数型, 数组
返回 (名字)
.子程序 过滤, 整数型, 公开 override final
.参数 a, 整数型
返回 (a)
.类 不可继承类, , 公开 终结
)ecc";
    p.files[file] = original.toUtf8();
    p.index["宏定义"] = Json{{"启用", true}, {"未启用", false}, {"系数", 2}};
    p.write(entry);
    Workbench w;
    w.setProject(Project::read(entry), entry);
    w.resize(985, 690);
    w.show();
    flush();
    auto page = w.editor();
    check(page && page->source() == original && w.symbols.excluded(file, 13) &&
              w.dependencies.problems().isEmpty(),
          "条件分支之外保持源码，跳过禁用的库");
    auto uiFont = w.hint->font();
    check(uiFont.families().contains("ECC Screen 12") && uiFont.pixelSize() == 12 &&
              !page->textEdit()->font().families().contains("ECC Screen 12"),
          "菜单提示的点阵字体与代码宋体分开");
    auto command = Symbol::command(w.dependencies.items.first().library, 52);
    check(command.description().contains("通用型 (all)") && command.parameterHelp(0).contains("变量"),
          "命令说明及参数提示包含 SDK 类型信息");
    auto query = [&](const Str &s, int line = 10) {
        return w.symbols.lookup(file, line, s, s.size(), true);
    };
    auto contains = [&](const Str &s, const Str &name, int line = 10) {
        for (const auto &item : query(s, line).entries)
            if (item.name == name)
                return true;
        return false;
    };
    check(contains("#ifdef WIN", "WIN64") && contains("#ifdef WIN", "WIN32") &&
              contains("#如果定", "如果定义") && contains("#if 数", "数值") &&
              !contains("#if 数", "数值", 3) && !contains(".局部变量 a, 不可", "不可见类"),
          "双语指令、内置宏、文件宏作用域和禁用分支补全");
    check(contains(".子程序 测试, , 重", "重写", 26) && !contains(".子程序 测试, , 重", "重写", 4),
          "仅在类方法声明中补全重写标记");
    auto invoke = [&](const Str &action, std::function<void(QDialog *)> interact) {
        auto a = w.findChild<QAction *>(action);
        check(a && a->isEnabled(), "没有可用的菜单项 " + action);
        bool opened = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                opened = true;
                interact(d);
            }
        });
        a->trigger();
        flush();
        check(opened, "对话框未显示 " + action + "  " + w.log->toPlainText());
    };
    bool previewed = false;
    invoke("macroSettings", [&](QDialog *d) {
        auto platform = d->findChild<QComboBox *>("macroPlatform");
        auto edit = d->findChild<QPlainTextEdit *>("macroDefinitions");
        auto preview = d->findChild<QPlainTextEdit *>("macroPreview");
        if (!platform || !edit || !preview) {
            d->reject();
            return;
        }
        platform->setCurrentIndex(platform->findData("win32"));
        previewed =
            preview->toPlainText().contains("返回 (32)") && !preview->toPlainText().contains("#ifdef");
        platform->setCurrentIndex(platform->findData("Windows-x64"));
        previewed &=
            preview->toPlainText().contains("返回 (64)") && !preview->toPlainText().contains("返回 (32)");
        platform->setCurrentIndex(platform->findData("Linux-arm64"));
        previewed &=
            preview->toPlainText().contains("返回 (3)") && !preview->toPlainText().contains("不可见类");
        previewed &= edit->toPlainText().contains("启用=1") && edit->toPlainText().contains("未启用=0");
        edit->appendPlainText("选项=7");
        d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok)->click();
    });
    check(previewed && w.modified && w.project.index["宏定义"].toObject()["选项"].toString() == "7" &&
              contains("#ifdef 选", "选项") && page->source() == original,
          "预览切换、工程宏应用及原稿保护");
    check(query("#if 启用").entries.value(0).help == "1" &&
              query("#if 未启用").entries.value(0).help == "0",
          "逻辑型工程宏提示与宏预览一致");
    bool validBases = false;
    invoke("insertClass", [&](QDialog *d) {
        auto name = d->findChild<QLineEdit *>("className");
        auto base = d->findChild<QComboBox *>("baseClass");
        auto lifetime = d->findChild<QCheckBox *>("classLifetime");
        if (!name || !base || !lifetime) {
            d->reject();
            return;
        }
        auto ok = d->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Ok);
        name->setText("初代");
        validBases = !ok->isEnabled() && base->findText("不可继承类") == -1 &&
                     base->findText("不可见类") == -1 && base->findText("父类") >= 0;
        for (auto value : {"整数型", "字节集型", "字体"}) {
            name->setText(value);
            validBases &= !ok->isEnabled();
        }
        name->setText("按钮");
        validBases &= ok->isEnabled();
        base->setCurrentText("父类");
        name->setText("子类");
        lifetime->setChecked(true);
        if (ok->isEnabled())
            ok->click();
        else
            d->reject();
    });
    auto derived = w.editor();
    check(validBases && derived && derived != page && derived->source().contains(".类 子类, 父类") &&
              derived->source().contains(".构造") && derived->source().contains(".析构"),
          "类向导、过滤和构造析构");
    auto initial = derived->source();
    for (int n : {6, 4}) {
        derived->go(n);
        derived->execute(Editor::InsertParameter);
        check(derived->source() == initial, "构造和析构方法不允许插入参数");
    }
    derived->execute(Editor::InsertLocal);
    check(derived->source().contains(".构造\n.局部变量"), "构造方法可声明局部变量");
    derived->undo();
    check(derived->source() == initial, "撤销构造方法中的局部变量");
    derived->go(2);
    bool picked = false;
    invoke("overrideMethod", [&](QDialog *d) {
        auto list = d->findChild<QListWidget *>("inheritedMethods");
        picked = list && list->count() == 1 && list->item(0)->text().contains("父类.获取");
        d->accept();
    });
    auto result = derived->source();
    check(
        picked &&
            result.contains(
                ".子程序 获取, 文本型, 公开 重写\n.参数 名字, 文本型, 参考 可空, 示例  ' 备注\n.参数 项目, 整数型, 数组\n"),
        "继承向导跳过终结与生命周期方法，保留完整签名  " + result);
    snapshot("class", derived);
    derived->undo();
    flush();
    check(derived->source() == initial, "重写方法作为一次编辑撤销");
    derived->redo();
    flush();
    check(derived->source() == result, "重做方法");
    auto method = derived->textEdit()->document()->find(".子程序 获取").blockNumber() + 1;
    derived->go(method);
    for (int i = 0; i < 5; ++i)
        QTest::keyClick(derived->textEdit(), Qt::Key_Tab);
    QTest::keyClick(derived->textEdit(), Qt::Key_Space);
    flush();
    check(derived->source().contains("公开 重写 终结") && derived->source().contains("参考 可空, 示例"),
          "类方法表格切换终结不破坏重写和参数标志  " + derived->source());
    check(w.save(false), "保存带宏和新类的工程");
    const auto stored = readFile(entry);
    check(stored.startsWith(".易工程 3, ") && stored.contains("\n.宏定义\n") &&
              stored.contains("\n启用, 真\n") && stored.contains("\n选项, “7”\n") &&
              stored.contains("\n.源码\n"),
          "IDE 按行保存源码和工程宏，保留逻辑值与数字文本的区别");
    auto saved = Project::read(entry);
    check(saved.index.value("宏定义").toObject() ==
                  Json{{"启用", true}, {"未启用", false}, {"系数", 2}, {"选项", "7"}} &&
              saved.files[file] == original.toUtf8() &&
              Source::parse(preprocess(saved)).units.last().methods.last().sealed,
          "宏和类保存回工程后语法分析");
    Str guarded = "#if 1\n.类 可选类, 父类\n#else\n.类 其他类\n#endif\n";
    auto guardedFile = Str("条件.ecc");
    w.symbols.update(guardedFile, guarded);
    Editor branch(guardedFile, guarded, &w.symbols);
    branch.go(2);
    branch.selectMethod("获取", {"文本型", {}}, {}, "公开 重写");
    auto active = expandSource(branch.source(), guardedFile, {}, MacroTarget::host(), true).text;
    check(active.trimmed() == ".类 可选类, 父类\n.子程序 获取, 文本型, 公开 重写" &&
              branch.source().endsWith("#else\n.类 其他类\n#endif\n") &&
              branch.textEdit()->textCursor().block().text().isEmpty(),
          "插入的方法和待编辑的空行留在当前类所在的条件分支内  " + branch.source());
}

void UiTest::conditionalInput() {
    const Str file = "分支.ecc";
    CompletionIndex symbols;
    symbols.reset(Project{}, {});
    auto checkPair = [&](const Str &opening, const Str &ending) {
        const Str prefix = ".版本 2\n.程序集 编程\n.子程序 演示\n";
        auto original = prefix + opening;
        Editor page(file, original, &symbols);
        page.resize(560, 350);
        page.show();
        flush();
        auto edit = page.textEdit();
        edit->moveCursor(QTextCursor::End);
        QTest::keyClick(edit, Qt::Key_Return);
        flush();
        auto paired = page.source();
        check(paired == original + "\n    \n" + ending + "\n" && edit->textCursor().blockNumber() == 4,
              "条件编译与作用域回车配对、自动缩进  " + paired);
        page.undo();
        flush();
        check(page.source() == original, "一次撤销还原配对前文本");
        page.redo();
        flush();
        page.go(4);
        page.toggleFold();
        flush();
        check(!edit->document()->findBlockByNumber(4).isVisible(), "可折叠条件编译与作用域");
        page.toggleFold();
        flush();
        edit->moveCursor(QTextCursor::EndOfBlock);
        QTest::keyClick(edit, Qt::Key_Return);
        flush();
        check(page.source().count(ending) == 1, "有结束指令的情况下不重复补齐  " + page.source());
    };
    checkPair("#ifdef WIN64", "#endif");
    checkPair("＃如果定义 WIN32", "＃如果结束");
    checkPair(".作用域", ".作用域结束");
    auto typeCondition = [&](const Str &condition) {
        const Str prefix = ".程序集 入口\n.子程序 演示\n";
        Editor input(file, prefix, &symbols);
        input.resize(600, 340);
        input.show();
        flush();
        auto edit = input.textEdit();
        edit->moveCursor(QTextCursor::End);
        QTest::keyClicks(edit, condition);
        flush();
        check(input.source() == prefix + condition,
              "键入宏指令时保留条件中的空格和注释  " + input.source());
        QTest::keyClick(edit, Qt::Key_Return);
        flush();
        check(input.source() == prefix + condition + "\n    \n#endif\n",
              "逐字输入指令后自动配对和缩进  " + input.source());
        input.undo();
        flush();
        check(input.source() == prefix + condition, "逐字输入后仅撤销配对");
    };
    typeCondition("#ifdef WIN64");
    typeCondition("#if defined(WIN32) && defined(X86)");
    typeCondition("#if WIN32 || WIN64 ' WIN note");
    const Str declarations =
        "#if 标志\n.类 甲, 乙\n#else\n.程序集 丙\n#endif\n.子程序 取值, 整数型, 公开, 说明\n返回 (1)";
    auto p = Project::create("条件", false);
    auto switchBranch = [&](bool enabled) {
        p.index["宏定义"] = Json{{"标志", enabled}};
        p.files[p.editableSources().first()] = declarations.toUtf8();
        symbols.reset(p, {});
    };
    switchBranch(true);
    Editor owner(p.editableSources().first(), declarations, &symbols);
    owner.resize(600, 380);
    owner.show();
    flush();
    auto hasClassColumns = [&] {
        owner.go(6);
        for (int i = 0; i < 5; ++i)
            QTest::keyClick(owner.textEdit(), Qt::Key_Tab);
        return owner.textEdit()->textCursor().blockNumber() == 5;
    };
    check(hasClassColumns() && owner.currentUnit() == "甲", "未启用的程序集不能去掉类的重写和终结列");
    switchBranch(false);
    owner.refreshColors();
    flush();
    check(!hasClassColumns() && owner.currentUnit() == "丙", "改动工程宏时同步切换类和程序集表格");
    switchBranch(true);
    owner.refreshColors();
    flush();
    check(hasClassColumns() && owner.source() == declarations, "切回类声明表保留原始属性和备注");
    const Str hiddenUnit = ".类 容器\n#if 0\n.程序集 临时\n#endif\n.子程序 运行\n返回 ()";
    symbols.update(file, hiddenUnit);
    Editor folded(file, hiddenUnit, &symbols);
    folded.go(1);
    folded.toggleFold();
    check(!folded.textEdit()->document()->lastBlock().isVisible(),
          "未启用的程序集不会截断活动类的折叠范围");
    Editor stops(file, ".程序集 示例\n.子程序 测试\n#if 0\n返回 (1)\n#else\n返回 (0)\n#endif", &symbols);
    for (int n : {3, 4, 5, 7}) {
        stops.go(n);
        stops.toggleBreakpoint();
    }
    check(stops.breakpoints().isEmpty(), "条件指令和不活动分支没有断点");
    auto cursor = QTextCursor(stops.textEdit()->document()->findBlockByNumber(2));
    cursor.movePosition(QTextCursor::EndOfBlock);
    cursor.movePosition(QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
    cursor.insertText("1");
    for (int n : {4, 6}) {
        stops.go(n);
        stops.toggleBreakpoint();
    }
    check(stops.breakpoints() == QSet<int>{4}, "修改宏条件后立即切换可执行行");
    stops.undo();
    stops.go(4);
    check(!stops.executableLine() && stops.breakpoints() == QSet<int>{4}, "暂时停用分支仍保留断点位置");
    stops.redo();
    stops.go(4);
    check(stops.executableLine() == 4 && stops.breakpoints() == QSet<int>{4}, "重启分支恢复断点");
    const Str start = ".程序集 编程\n.子程序 演示\n#if 0\n    .如果真 (真)\n    #else";
    Editor page(file, start + "\n#endif\n", &symbols);
    page.go(5);
    page.textEdit()->moveCursor(QTextCursor::EndOfBlock);
    QTest::keyClick(page.textEdit(), Qt::Key_Return);
    flush();
    check(page.source().contains("\n#else\n    \n#endif"),
          "未启用分支的未闭合流程不影响后续分支缩进  " + page.source());
}

void UiTest::completionScopes(const Project &saved) {
    CompletionIndex index;
    for (bool legacy : {false, true}) {
        auto demo = Project::create("变体补全", false);
        if (legacy)
            demo.index["原格式"] = Json{};
        auto core = Library::load({}, "krnln");
        index.reset(demo, {core});
        index.update("查询.ecc", ".程序集 示例\n.子程序 运行\n.局部变量 数据, 变体型\n");
        auto query = [&](const Str &s) {
            return index.lookup("查询.ecc", 4, s, s.size(), true);
        };
        check(hasSuggestion(query("数据."), "取文本") && hasSuggestion(query("数据."), "取对象") &&
                  hasSuggestion(query(".局部变量 甲, krnln."), "对象"),
              "新旧工程都要补全 COM 类型和取对象方法");
        check(nativeDefinition(core, 616).file.endsWith("variants.cpp") &&
                  libraryCommandHelp(core, 616, "变体型").contains("COM"),
              "变体型提供 Windows COM 接口说明和实现跳转");
    }
    index.reset(saved, {nativeLibrary("CnCalendar"), nativeLibrary("iext2")});
    Str prefix = "取交节气时刻 (2024, #节气.";
    auto entries = index.lookup(saved.paths("源码").first(), 3, prefix, prefix.size(), true);
    check(entries.entries.size() == 24 && entries.signature.contains("节气序号"), "支持库枚举补全和签名");
    index.reset(saved, {nativeLibrary("RegEx"), nativeLibrary("DeelxRegEx")});
    index.update(
        "查找.ecc",
        ".程序集 示例\n.子程序 运行\n.局部变量 模式, 正则表达式DEELX\n.局部变量 正则, 正则表达式\n");
    auto regexQuery = [&](const Str &s) {
        return index.lookup("查找.ecc", 5, s, s.size(), true);
    };
    auto resultMethods = regexQuery("模式.搜索全部 (变量, )[1].");
    check(hasSuggestion(resultMethods, "取匹配文本") && hasSuggestion(resultMethods, "获取分组开始位置") &&
              !hasSuggestion(resultMethods, "创建") && !hasSuggestion(resultMethods, "复制构造"),
          "支持库对象返回数组的链式补全");
    check(regexQuery("正则.搜索 (文本, ").signature.contains("起始搜索位置 整数型 ＝ 1"),
          "按原版支持库显示非空默认值");
    check(hasSuggestion(regexQuery("模式.创建 (文本, #正则常量.hl"), "忽略大小写"), "非连续枚举值补全");
    check(!hasSuggestion(regexQuery("模式."), "对象匹配") &&
              !hasSuggestion(regexQuery("模式."), "释放字符串") &&
              hasSuggestion(regexQuery("模式."), "搜索全部"),
          "源码支持库隐藏旧接口仍保留公开成员");
    index.reset(saved, {nativeLibrary("eCalc")});
    index.update("查找.ecc", ".程序集 计算\n.子程序 运行\n.局部变量 数, 大数\n.局部变量 算, 矩阵运算\n");
    check(hasSuggestion(regexQuery("数."), "四舍五入") && !hasSuggestion(regexQuery("数."), "求次方") &&
              !hasSuggestion(regexQuery("数."), "大数复制构造") &&
              hasSuggestion(regexQuery("算."), "矩阵相乘") &&
              !hasSuggestion(regexQuery("算."), "复矩阵相乘"),
          "数值库只提示原版公开方法");
    index.update("查找.ecc",
                 ".程序集 使用\n.子程序 运行\n.局部变量 本地, 傅立叶变换\n"
                 ".局部变量 来自库, eCalc.傅立叶变换\n\n.类 傅立叶变换\n.子程序 包装方法, , 公开\n");
    check(hasSuggestion(regexQuery(".局部变量 库, eCALC.flybh"), "傅立叶变换") &&
              hasSuggestion(regexQuery("来自库."), "求傅立叶变换") &&
              !hasSuggestion(regexQuery("来自库."), "包装方法") &&
              hasSuggestion(regexQuery("本地."), "包装方法") &&
              !hasSuggestion(regexQuery("本地."), "求傅立叶变换"),
          "同名包装类与支持库类型的作用域互相独立");
}
} // namespace e::ide
