#include "workbench.hpp"
#include "platform/display.hpp"
#include "native_source.hpp"
#include "native_dispatch.hpp"
#include "edit_language.hpp"
#include "argument_rows.hpp"
#include "libs/advancedtabs.hpp"
#include "libs/extensions.hpp"
#include <QCryptographicHash>
#include <QtEndian>
#include <QtTest/QTest>
#include <cstdio>

namespace e::ide {
class UiTest {
    static void check(bool value, const Str &msg) { require(value, "界面测试失败  " + msg); }
    static void flush() {
        QApplication::sendPostedEvents();
        QApplication::processEvents();
    }
    static void extensionPreview() {
        Designer page({{"名称", "窗口"}, {"宽度", 530}, {"高度", 380}});
        auto image =
            Bytes::fromHex("424d460000000000000036000000280000000200000002000000010018000000"
                           "00001000000000000000000000000000000000000000ff0000ff00000000ffffff00ff000000");
        page.resource = [&](const Str &name) {
            return name == "图" ? image : Bytes("preview-only.avi");
        };
        page.resize(600, 440);
        page.add("高级选择夹", {40, 40, 260, 192});
        page.setPropertyValue("表头方向", 2);
        page.setPropertyValue("页标题", List{"甲", "乙"});
        // A vertical header leaves the upper part of the page usable.
        page.add("超级按钮", {90, 48, 108, 34});
        check(page.selected()["父组件"] == "高级选择夹1" && page.selected()["顶边"] == 8,
              "左侧页签的顶部可放组件");
        page.setPropertyValue("选择框方式", true);
        page.setPropertyValue("通常图片", "图");
        page.add("IP编辑框", {320, 32, 164, 28});
        page.setPropertyValue("地址", "192.168.001.23");
        page.add("分隔条", {306, 32, 6, 172});
        page.add("超级编辑框", {320, 76, 150, 52});
        page.add("卷帘式菜单", {320, 148, 150, 72});
        page.add("高级影像框", {320, 236, 150, 68});
        Bytes raw(36, 0);
        qToLittleEndian<quint32>(1, raw.data());
        qToLittleEndian<quint32>(255, raw.data() + 16);
        page.setPropertyValue("原格式",
                              Json{{"属性", List{Str::fromLatin1(raw.toHex()), Json{{"资源", "路径"}}}}});
        page.show();
        flush();
        auto original = page.data();
        bool valid = false;
        QPoint target;
        QTimer::singleShot(0, &page, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto widget = [&](const Str &name) {
                return dialog->findChild<QWidget *>(name + "1");
            };
            auto tabs = widget("高级选择夹");
            auto button = qobject_cast<QPushButton *>(widget("超级按钮"));
            auto ip = widget("IP编辑框"), film = widget("高级影像框");
            QRect content;
            QVector<QRect> headers;
            if (tabs && button && rt::extension(button) && rt::extension(ip) && rt::extension(film) &&
                rt::extension(widget("超级编辑框")) && rt::extension(widget("卷帘式菜单")) &&
                rt::extension(widget("分隔条")) && rt::advancedTabsGeometry(tabs, content, headers) &&
                headers.size() == 2 && !headers[1].isEmpty()) {
                target = headers[1].center() + QPoint(55, 78);
                button->click();
                valid = content.left() > 10 && button->mapTo(tabs, QPoint()) == QPoint(50, 8) &&
                        button->isChecked() &&
                        rt::extension(button)->readBytes(button, "通常图片") == image &&
                        rt::extension(ip)->read(ip, "地址") == "192.168.1.23" &&
                        rt::extension(film)->read(film, "背景颜色") == "255" &&
                        rt::extension(film)->read(film, "影像文件名") == "";
            }
            dialog->reject();
        });
        page.preview();
        check(valid && page.data() == original, "扩展控件预览共用运行时布局，加载项目资源，不打开外部媒体");
        QTest::mouseClick(page.viewport(), Qt::LeftButton, Qt::NoModifier, target);
        flush();
        check(page.selected()["现行子夹"] == 1, "设计画布的侧边页签和运行时命中位置一致");
    }
    static void inputLanguage(const CompletionIndex &symbols, const Str &file) {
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
        check(configured.lookup(file, 4, name, name.size()).entries.value(0).name == "遍历次数",
              "新名称词组");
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
    static void snapshot(const Str &name, QWidget *widget) {
        if (qEnvironmentVariable("ECC_SHOW_INPUT") != name)
            return;
        QByteArray png;
        QBuffer buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        widget->grab().save(&buffer, "PNG");
        std::puts(png.toBase64().constData());
        std::fflush(stdout);
    }
    static void inheritedCompletion() {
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
        check(query("krnln.read").entries.value(0).owner == "Base" &&
                  query("krnln.加入成员").entries.isEmpty(),
              "同名变量优先于核心库限定名");
    }
    static void conditionalLibraryDialog() {
        QTemporaryDir temp;
        check(temp.isValid(), "条件支持库临时目录");
        const auto file = temp.filePath("独立.ecc"), name = Str("分支接口");
        const auto sdk = Str("installed/e/lib/BmpOperate.fne");
        const auto location = temp.filePath("文件/分支接口.fne");
        const bool localSdk = QFileInfo::exists(sdk);
        if (localSdk)
            check(QDir().mkpath(temp.filePath("文件")) && QFile::copy(sdk, location), "准备待定位的接口");
        saveFile(file,
                 ".版本 2\n#ifdef WIN32\n.支持库 分支接口\n#endif\n.程序集 检查\n.子程序 演示\n返回 ()\n");
        Workbench w;
        w.open(file, false);
        w.show();
        flush();
        const auto start = w.project;
        auto exercise = [&](bool locate) {
            bool switched = false;
            QTimer watchdog;
            watchdog.setInterval(5000);
            QObject::connect(&watchdog, &QTimer::timeout, &w, [] {
                if (auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget()))
                    modal->reject();
            });
            watchdog.start();
            QTimer::singleShot(0, &w, [&] {
                auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!d)
                    return;
                auto selector = d->findChild<QComboBox *>("dependencyTarget");
                auto table = d->findChild<QTreeWidget *>("references");
                auto browse = d->findChild<QPushButton *>("locate");
                if (!selector || !table || !browse) {
                    d->reject();
                    return;
                }
                auto rows = [&] {
                    return table->findItems(name, Qt::MatchExactly);
                };
                auto host =
                    selector->currentData().toString() == MacroTarget::host().name() && rows().isEmpty();
                selector->setCurrentIndex(selector->findData(MacroTarget::legacy().name()));
                switched = host && rows().size() == 1 && table->currentItem() == rows().first() &&
                           browse->isEnabled() && table->currentItem()->text(3).contains(name + ".fne");
                if (!switched || !locate) {
                    d->reject();
                    return;
                }
                QTimer::singleShot(30, d, [&] {
                    auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (auto picker = qobject_cast<QFileDialog *>(modal)) {
                        picker->setDirectory(QFileInfo(location).absolutePath());
                        picker->selectFile(location);
                        if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                            edit->setText(location);
                        modal->accept();
                    } else if (modal)
                        modal->reject();
                });
                browse->click();
                selector->setCurrentIndex(0);
                switched &= rows().isEmpty();
                d->accept();
            });
            w.manageDependencies();
            flush();
            check(switched, "依赖管理可选择 Windows x86 并定位该分支的支持库，切回本机后仍隐藏");
        };
        exercise(false);
        check(!w.modified && w.project.index == start.index && w.project.files == start.files,
              "取消跨目标定位不修改工程");
        if (!localSdk)
            return;
        exercise(true);
        const auto libraries = w.project.paths("支持库");
        check(
            w.modified && !w.canSaveSingleSource() && libraries.size() == 1 &&
                json(w.project.files.value(libraries.first()))["按源码引用"].toBool() &&
                w.dependencies.nativeTargets() == allPlatforms() && w.dependencies.legacyErrors.isEmpty() &&
                w.program->findItems(" （本机未启用）", Qt::MatchEndsWith | Qt::MatchRecursive).size() == 1,
            "单文件工程保存非本机库的位置，程序树标注未启用，原格式可以解析");
        bool folderPrompt = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                folderPrompt = qobject_cast<QFileDialog *>(d) != nullptr;
                d->reject();
            }
        });
        check(!w.save(false) && folderPrompt && w.modified && w.path == file &&
                  readFile(file) == start.files.first(),
              "取消另存工程时保留源码、依赖和编辑状态");
    }
    static void languageExtensions() {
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
            previewed &= preview->toPlainText().contains("返回 (64)") &&
                         !preview->toPlainText().contains("返回 (32)");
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
    static void conditionalInput() {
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
        Editor stops(file, ".程序集 示例\n.子程序 测试\n#if 0\n返回 (1)\n#else\n返回 (0)\n#endif",
                     &symbols);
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
    static void signatureTable() {
        const Str source = R"ecc(.版本 2
.程序集 启动程序集
.子程序 _启动子程序, 整数型
返回 (0)

.子程序 ReadVersion_Get, 文本型, 公开
.参数 NeedServer, 文本型, 可空, 测试，甲, 乙
.参数 版本号, 文本型, 参考
.参数 条目, 整数型, 数组
.局部变量 sr, 文本型
.局部变量 t, 文本型

t ＝ “1.5.24”
.如果真 (版本号 ＝ “10”)
    t ＝ “1.5.25”
.如果真结束
sr ＝ “中文 ABC.xyz 说” ＋ “12345”
返回 (t)

.子程序 取项, 整数型, , 第二个子程序的说明比参数长
.参数 a, 整数型
.参数 b, 整数型, 可空
返回 (a)
)ecc";
        Editor page("样式.ecc", source);
        page.resize(588, 636);
        page.show();
        flush();
        page.go(3);
        flush();
        auto edit = page.textEdit();
        snapshot("style", &page);
        auto line = [&](int n) {
            return edit->document()->findBlockByNumber(n - 1);
        };
        auto y = [&](int n) {
            return edit->cursorRect(QTextCursor(line(n))).center().y();
        };
        auto key = [&](Qt::Key k) {
            QTest::keyClick(edit, k);
            flush();
        };
        auto click = [&](int x, int n) {
            QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, {x, y(n)});
            flush();
        };
        // The native text cursor can vary by a pixel with a fallback glyph.
        // Measure the actual block geometry for exact row and gap sizes.
        auto height = [&](int n) {
            return qRound(edit->document()->documentLayout()->blockBoundingRect(line(n)).height());
        };
        auto row = height(8);
        check(row >= 21 && height(7) == 2 * row && height(9) == row && height(10) == 2 * row + 4,
              "参数表头紧接子程序，局部变量另起一表");
        auto grid = [&](int n, int offset = 0) {
            auto shot = edit->viewport()->grab().toImage();
            auto scale = shot.devicePixelRatio();
            auto center = y(n) + offset;
            QVector<int> xs;
            bool last = false;
            for (int x = 0; x < shot.width(); ++x) {
                auto bar = [&](int dy) {
                    return shot.pixelColor(x, qRound((center + dy) * scale)) == QColor("#888888");
                };
                bool column = bar(0) && bar(7) && bar(-7);
                if (column && !last)
                    xs.append(qRound(x / scale));
                last = column;
            }
            return xs;
        };
        auto joined = [&](int n) {
            auto proc = grid(n), args = grid(n + 1);
            check(proc.size() == 6 && args.size() == 7 && args.mid(0, 5) == proc.mid(0, 5) &&
                      args.last() == proc.last(),
                  "子程序和参数前四列对齐，共用左右边界");
            return args;
        };
        auto initial = joined(6), other = joined(20);
        check(grid(9) == initial && grid(22) == other && initial[1] > other[1] &&
                  grid(10).value(1, INT_MAX) < initial[1],
              "每个子程序的列宽独立，长备注跨两列");
        auto shot = edit->viewport()->grab().toImage();
        auto background = [&](int n) {
            return shot.pixelColor(qRound(3 * shot.devicePixelRatio()),
                                   qRound((y(n) - row) * shot.devicePixelRatio()));
        };
        check(background(6) == QColor("#e6eee4") && background(7) == background(6) &&
                  background(10) == QColor("#dbe5ef"),
              "参数表和子程序底色相同，局部变量浅蓝色");
        auto checkSpacing = [&] {
            auto b = line(13);
            edit->cursorRect(QTextCursor(b));
            auto run = b.layout()->lineAt(0);
            auto begin = b.text().indexOf("“");
            auto end = b.text().indexOf("”");
            QFontMetricsF metrics(edit->font());
            check(begin >= 0 && end > begin, "源文保留引号");
            for (int i = begin; i <= end; ++i)
                check(qAbs(run.cursorToX(i + 1) - run.cursorToX(i) -
                           metrics.horizontalAdvance(b.text().at(i))) < 0.6,
                      "引号、版本号和小数点保留字体原始字距");
        };
        checkSpacing();
        page.showSource(true);
        flush();
        checkSpacing();
        page.showSource(false);
        flush();
        check(page.source() == source && joined(6) == initial, "切换源码视图不改变字体间距和声明");
        click((initial[3] + initial[4]) / 2, 7);
        check(line(7).text() == ".参数 NeedServer, 文本型, , 测试，甲, 乙", "点击参数表的可空列");
        key(Qt::Key_Space);
        check(page.source() == source, "空格切换可空不影响备注");
        click(initial[5] + 6, 7);
        key(Qt::Key_End);
        check(edit->textCursor().blockNumber() == 6 && edit->textCursor().atBlockEnd(),
              "备注中的中英文逗号仍在同一个可编辑单元格中");
        QTest::keyClick(edit, Qt::Key_X);
        flush();
        check(line(7).text().endsWith("测试，甲, 乙x"), "在参数备注末尾追加内容");
        page.undo();
        flush();
        check(page.source() == source, "备注撤销保留原始逗号与空格");
        click(7, 9);
        key(Qt::Key_End);
        QInputMethodEvent ime;
        ime.setCommitString("这是一个很长的测试参数名称");
        QApplication::sendEvent(edit, &ime);
        flush();
        check(joined(6)[1] > initial[1] && grid(7) == grid(9) && joined(20) == other,
              "输入长参数名时整组联动");
        page.undo();
        flush();
        check(joined(6) == initial && page.source() == source, "撤销长参数名后重新收窄列宽");
        page.go(3);
        key(Qt::Key_Return);
        check(line(4).text().trimmed() == ".参数" && height(4) == 2 * row && joined(3).size() == 7,
              "回车插入的首个参数并入子程序表");
        key(Qt::Key_F10);
        check(page.source() == source && joined(6) == initial, "删除最后一个参数后保留独立的子程序");
        page.go(6);
        page.toggleFold();
        flush();
        check(!line(7).isVisible() && !line(10).isVisible() && line(20).isVisible(),
              "折叠子程序时一并隐藏参数和局部变量");
        page.toggleFold();
        flush();
        check(joined(6) == initial && page.source() == source, "展开后表格位置恢复");

        const Str types = R"ecc(.版本 2
.数据类型 类型表, 公开, 示例
.成员 值, 整数型
.成员 VeryLongNumberMemberName, 长整数型, , , 说明
.成员 坐标, 短整数型, , "2,3", 末项
.数据类型 第二个类型名, , 这是一条比所有成员都要长的类型说明
.成员 one, 整数型
.成员 二, 字节型, 参考
.数据类型 第三个类型
.成员 长度, 整数型)ecc";
        page.resize(790, 462);
        edit->setPlainText(types);
        flush();
        page.go(2);
        flush();
        snapshot("record", &page);
        auto recordTable = [&](int n) {
            auto head = grid(n), members = grid(n + 1);
            check(head.size() == 4 && members.size() == 6 && head.mid(0, 3) == members.mid(0, 3) &&
                      head.last() == members.last() && height(n) == 2 * row + 8 && height(n + 1) == 2 * row,
                  "类型和成员共用前两列与外框，成员表头紧贴类型名");
            return members;
        };
        auto firstType = recordTable(2), secondType = recordTable(6), thirdType = recordTable(9);
        check(grid(4) == firstType && grid(5) == firstType && height(5) == row &&
                  firstType[1] > secondType[1] && secondType.last() > thirdType.last(),
              "长成员名撑开本组首列，长类型说明撑开本组备注");
        shot = edit->viewport()->grab().toImage();
        check(background(2) == QColor("#e6eee4") && background(3) == background(2),
              "数据类型和成员共用浅绿表头");
        click((secondType[2] + secondType[3]) / 2, 8);
        check(line(8).text() == ".成员 二, 字节型", "成员传址列取消参考");
        key(Qt::Key_Space);
        check(page.source() == types, "成员传址列恢复标准参考标志");
        click(firstType[3] + 6, 5);
        key(Qt::Key_End);
        key(Qt::Key_4);
        check(line(5).text() == R"(.成员 坐标, 短整数型, , "2,34", 末项)",
              "成员数组列可编辑维度并保留引号和备注");
        page.undo();
        flush();
        click(7, 4);
        key(Qt::Key_End);
        key(Qt::Key_X);
        check(recordTable(2)[1] > firstType[1] && grid(5) == grid(3) && recordTable(6) == secondType,
              "编辑成员名时只更新所属类型的列宽");
        page.undo();
        flush();
        page.go(2);
        page.toggleFold();
        flush();
        check(!line(3).isVisible() && !line(5).isVisible() && line(6).isVisible(),
              "折叠类型只隐藏自己的成员");
        page.toggleFold();
        flush();
        check(recordTable(2) == firstType && page.source() == types, "展开类型还原列宽和源码");
        edit->setPlainText(".版本 2\n.数据类型 新类型");
        flush();
        page.go(2);
        key(Qt::Key_Return);
        check(line(3).text().trimmed() == ".成员" && recordTable(2).size() == 6,
              "新增的首个成员接在类型名下方");

        const Str imports = R"ecc(.版本 2
.DLL命令 BringWindowToTop, 逻辑型, “user32.dll”, “BringWindowToTop”, 公开, 窗口置顶
.参数 hwnd, 整数型, , "hwnd,欲带至顶部的那个窗口的句柄"
.参数 第二项, 整数型, 参考 数组
.DLL命令 GetTickCount, 整数型, “kernel32.dll”, “GetTickCount”
.外部命令 取长度, 整数型, “libc”, “strlen”, Linux, 公开, 取文本长度
.参数 内容, 文本型
)ecc";
        page.resize(900, 555);
        edit->setPlainText(imports);
        flush();
        page.go(2);
        flush();
        snapshot("dll", &page);
        auto importTable = [&](int n) {
            auto head = grid(n), args = grid(n + 1);
            check(head.size() == 5 && args.size() == 6 && args.mid(0, 4) == head.mid(0, 4) &&
                      head.last() == args.last() && height(n + 1) == 2 * row,
                  "DLL 命令前三列和外框与参数表对齐");
            QVector<int> span{head.first(), head.last()};
            check(grid(n, 2 * row) == span && grid(n, 4 * row) == span && height(n) == 6 * row + 8,
                  "库文件名与入口名各占一行并横跨整表");
            return head;
        };
        auto dll = importTable(2), dllArgs = grid(3);
        check(dllArgs == grid(4) && height(4) == row && page.displayedLine(3) == 4 &&
                  page.displayedLine(5) == 6 && page.displayedLineCount() == 11,
              "每条 DLL 命令显示三个行号，参数顺延");
        shot = edit->viewport()->grab().toImage();
        check(background(2) == QColor("#e6eee4") && background(3) == background(2),
              "DLL 参数使用命令表的表头底色");
        auto next = grid(5), external = grid(6), params = grid(7);
        check(height(5) == 6 * row + 8 && next.size() == 5 && next != dll, "相邻的 DLL 命令独立排版");
        check(height(7) == 2 * row && external.size() == 8 && params.size() == 7 &&
                  external.mid(0, 6) == params.mid(0, 6) && external.last() == params.last(),
              "外部命令参数备注跨列");
        click((dll[2] + dll[3]) / 2, 2);
        check(line(2).text().endsWith("“BringWindowToTop”, , 窗口置顶"), "公开列仍对应源文第五个字段");
        key(Qt::Key_Space);
        click((dllArgs[2] + dllArgs[3]) / 2, 3);
        check(line(3).text() == R"(.参数 hwnd, 整数型, 参考, "hwnd,欲带至顶部的那个窗口的句柄")",
              "DLL 传址列写入标准参考标志，带逗号的备注不变");
        key(Qt::Key_Space);
        check(page.source() == imports, "切换 DLL 参数标志保留原始声明和备注");
        auto caretY = [&] {
            return edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center().y() -
                   edit->viewport()->y();
        };
        click(7, 2);
        key(Qt::Key_Down);
        check(page.displayedLine() == 2 && qAbs(caretY() - y(2) - 2 * row) < 2, "下移到库文件名");
        key(Qt::Key_Home);
        key(Qt::Key_X);
        check(line(2).text().contains("“xuser32.dll”, “BringWindowToTop”"), "编辑库名时保留引号");
        page.undo();
        flush();
        page.goDisplayed(3);
        flush();
        check(page.displayedLine() == 3 && edit->textCursor().blockNumber() == 1 &&
                  qAbs(caretY() - y(2) - 4 * row) < 2,
              "按显示行号跳到入口名，输入法光标紧随对应单元格");
        key(Qt::Key_End);
        key(Qt::Key_X);
        check(line(2).text().contains("“user32.dll”, “BringWindowToTopx”, 公开"), "入口名行独立编辑");
        page.undo();
        flush();
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, {8, y(2) + 2 * row});
        flush();
        check(page.displayedLine() == 2, "直接点击库名行");
        key(Qt::Key_Tab);
        check(page.displayedLine() == 3, "Tab 按可见表格顺序跳转");
        key(Qt::Key_Down);
        check(edit->textCursor().blockNumber() == 2 && page.displayedLine() == 4, "入口名下移到首个参数");
        key(Qt::Key_Up);
        key(Qt::Key_Up);
        check(page.displayedLine() == 2, "首个参数向上穿过入口名和库名");
        key(Qt::Key_Down);
        key(Qt::Key_Down);
        key(Qt::Key_End);
        QInputMethodEvent extra;
        extra.setCommitString("一个足以撑宽整张表的很长的窗口句柄参数名");
        QApplication::sendEvent(edit, &extra);
        flush();
        check(importTable(2)[1] > dll[1] && grid(3) == grid(4) && grid(5) == next,
              "长参数名只撑宽对应 DLL 命令");
        page.undo();
        flush();
        check(page.source() == imports && importTable(2) == dll && grid(3) == dllArgs,
              "撤销后 DLL 表重新收窄");
        page.go(2);
        key(Qt::Key_Return);
        check(line(5).text().trimmed() == ".参数" && grid(5) == grid(3),
              "命令名处回车在已有参数末尾新增一行");
        page.undo();
        flush();
        page.goDisplayed(3);
        key(Qt::Key_Return);
        check(line(3).text().trimmed() == ".参数" && line(4).text().contains("hwnd"),
              "入口名处回车插入首个参数");
        page.undo();
        flush();
        page.go(5);
        key(Qt::Key_Return);
        check(line(6).text().trimmed() == ".参数" && importTable(5).size() == 5,
              "回车新增参数直接接在 DLL 命令下面");
        key(Qt::Key_F10);
        check(page.source() == imports && grid(5) == next, "删除最后一个参数后恢复独立 DLL 命令");
        page.go(2);
        page.toggleFold();
        flush();
        check(!line(3).isVisible() && !line(4).isVisible() && line(5).isVisible(),
              "折叠仅包括本条 DLL 命令的参数");
        page.toggleFold();
        flush();
        check(importTable(2) == dll && grid(3) == dllArgs && page.source() == imports,
              "展开 DLL 命令恢复完整表格");
        page.showSource(true);
        flush();
        check(page.displayedLine(3) == 3 && page.displayedLineCount() == 8 && page.source() == imports,
              "源码视图恢复实际行号和单行声明");
        page.showSource(false);
        flush();
        edit->setPlainText(".版本 2\n.DLL命令 示例, 整数型\n.参数 文本, 文本型, 可空");
        flush();
        check(grid(3).size() == 7, "扩展语法已经使用可空时不隐藏该列");
        page.goDisplayed(2);
        page.pasteText("user32.dll");
        flush();
        page.goDisplayed(3);
        page.pasteText("MessageBoxW");
        flush();
        check(line(2).text() == ".DLL命令 示例, 整数型, “user32.dll”, “MessageBoxW”",
              "空库名和入口名可独立粘贴，自动补上分隔符与引号");
        page.resize(420, 99);
        flush();
        page.goDisplayed(3);
        flush();
        check(caretY() >= row / 2 && caretY() + row / 2 < edit->viewport()->height(),
              "编辑区高度不足一条 DLL 命令时也能跳到入口名");
        key(Qt::Key_Up);
        key(Qt::Key_Up);
        check(page.displayedLine() == 1 && caretY() >= row / 2, "小窗口内可从 DLL 入口名回到命令名");
        page.goDisplayed(2);
        key(Qt::Key_F10);
        check(line(2).text() == ".DLL命令 示例, 整数型, “”, “MessageBoxW”", "库文件名行按删除行只清空库名");
        page.undo();
        flush();
        check(line(2).text().contains("“user32.dll”"), "撤销清空库名");
        check(page.search("MessageBoxW") && caretY() >= row / 2 &&
                  caretY() + row / 2 < edit->viewport()->height(),
              "从库名查找入口名时可自动滚入可视区域");
        key(Qt::Key_F10);
        check(line(2).text().endsWith("“user32.dll”, “”"), "入口名内的选区按删除行也不能误删命令");
        page.undo();
        flush();
        page.resize(930, 440);
        flush();
        const Str wide = ".版本 2\n.DLL命令 示例, 整数型, “" + Str("a").repeated(86) +
                         ".dll”, “E”\n"
                         ".参数 这个参数名称超过了命令名, 整数型";
        // Compare the drawn right edges directly. Fractional display
        // scaling can round a logical font width by a pixel on Windows.
        edit->setPlainText(wide.section('\n', 0, 1));
        flush();
        page.go(2);
        flush();
        auto libraryOnly = grid(2);
        edit->setPlainText(wide);
        flush();
        page.go(2);
        flush();
        auto widened = importTable(2);
        check(libraryOnly.size() == 5 && libraryOnly.last() > next.last() && widened[1] > libraryOnly[1] &&
                  widened.last() == libraryOnly.last(),
              "长库名与长参数名同时存在时，表宽只需容纳较长的一行");
        page.toggleFold();
        flush();
        key(Qt::Key_Return);
        check(line(4).text().trimmed() == ".参数" && line(4).isVisible(),
              "收起 DLL 命令后新增参数会自动展开");
    }
    static void flowDrawing(CompletionIndex symbols, const Str &file) {
        const Str source = R"ecc(.版本 2
.程序集 图例
.子程序 测试
.判断循环首 (真)
    .如果真 (真)
        .计次循环首 (5, )
            .如果真 (真)
                返回 ()
            .如果真结束
        .计次循环尾 ()
        .如果真 (假)
            返回 ()
        .如果真结束
    .如果真结束
    跳出循环 ()
.判断循环尾 ()

.如果 (真)
    调试输出 (1)
.否则
    调试输出 (2)
.如果结束

.判断开始 (真)
    调试输出 (3)
.判断 (假)
    调试输出 (4)
.默认
    调试输出 (5)
.判断结束

返回 ()
)ecc";
        Editor page(file, source, &symbols);
        page.resize(525, 825);
        page.show();
        flush();
        auto edit = page.textEdit();
        page.go(4);
        flush();
        auto block = [&](int n) {
            return edit->document()->findBlockByNumber(n - 1);
        };
        auto y = [&](int n) {
            return edit->cursorRect(QTextCursor(block(n))).center().y();
        };
        auto screen = edit->viewport()->grab().toImage();
        auto ink = [&](int left, int top, int w, int h) {
            auto scale = screen.devicePixelRatio();
            int count = 0;
            for (int px = qRound(left * scale); px < qRound((left + w) * scale); ++px)
                for (int py = qRound(top * scale); py < qRound((top + h) * scale); ++py)
                    if (screen.valid(px, py) && screen.pixelColor(px, py) == QColor("#808080"))
                        ++count;
            return int(qRound(count / (scale * scale)));
        };
        snapshot("branches", &page);
        for (auto pair : {qMakePair(10, 48), qMakePair(16, 4)}) {
            int x = pair.second, cy = y(pair.first);
            check(ink(x + 2, cy - 2, 14, 5) >= 4 && ink(x - 4, cy + 2, 9, 7) == 0,
                  Str("循环尾 %1 只画直角，不应悬挂向下箭头").arg(pair.first));
        }
        check(ink(15, y(4) - 5, 6, 11) >= 10 && ink(59, y(6) - 5, 6, 11) >= 10, "内外层循环首向右进入");
        check(ink(66, y(8) + 3, 10, 12) >= 9, "如果真的结束箭头保留在最后一条语句下方");
        check(ink(14, y(21) - 5, 7, 11) >= 10 && ink(6, y(21) + 4, 9, 12) >= 9,
              "否则入口向右，条件汇合后的出口位于第二条竖线");
        check(ink(14, y(26) - 9, 7, 11) >= 10 && ink(14, y(29) - 5, 7, 11) >= 10,
              "判断的后继条件和默认分支分别有入口");
        page.go(11);
        page.toggleFold();
        flush();
        screen = edit->viewport()->grab().toImage();
        check(!block(12).isVisible() && ink(22, y(11) + 4, 9, 12) >= 9 && page.source() == source,
              "折叠后外层出口跟随最后一条可见语句");
        page.toggleFold();
        flush();
        symbols.settings.flowLines = false;
        screen = edit->viewport()->grab().toImage();
        check(ink(0, y(4) - 4, 20, 12) == 0 && page.source() == source, "关闭流程线不改变代码");
    }
    static void dragToEnd(QScrollBar *bar) {
        check(bar->isEnabled() && bar->maximum() > bar->minimum(), "应有可拖动的垂直滚动条");
        QStyleOptionSlider opt;
        opt.initFrom(bar);
        opt.orientation = Qt::Vertical;
        opt.minimum = bar->minimum();
        opt.maximum = bar->maximum();
        opt.pageStep = bar->pageStep();
        opt.sliderPosition = opt.sliderValue = bar->value();
        auto thumb =
            bar->style()->subControlRect(QStyle::CC_ScrollBar, &opt, QStyle::SC_ScrollBarSlider, bar);
        auto end = QPoint(thumb.center().x(), bar->height() - 2);
        QTest::mousePress(bar, Qt::LeftButton, Qt::NoModifier, thumb.center());
        QMouseEvent drag(QEvent::MouseMove, end, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(bar, &drag);
        QTest::mouseRelease(bar, Qt::LeftButton, Qt::NoModifier, end);
        flush();
        check(bar->value() == bar->maximum(), "实际拖动滑块应到达滚动上限");
    }
    static void scrollProjection(CompletionIndex symbols, const Str &file) {
        Str source = ".版本 2\n.程序集 窗口程序集1\n.子程序 第一段\n";
        source += Str("调试输出 (1)\n").repeated(224);
        const int head = source.count('\n') + 1;
        source += ".子程序 第二段\n.参数 次数, 整数型\n.局部变量 i, 整数型\n";
        source += Str("调试输出 (i)\n").repeated(85);
        source += "信息框 (到文本 (1 ＋ 2), 0, , )\n返回 ()";
        Editor page(file, source, &symbols);
        page.restoreFolds({{head, 0}});
        page.resize(810, 325);
        page.show();
        flush();
        auto edit = page.textEdit();
        auto doc = edit->document();
        auto bar = edit->verticalScrollBar();
        auto gutter = page.findChild<QWidget *>("lineNumbers");
        auto rect = [&](const QTextBlock &block) {
            return edit->cursorRect(QTextCursor(block));
        };
        auto bottom = [&](const QTextBlock &last, const Str &what) {
            bar->setValue(bar->maximum());
            flush();
            const auto box = rect(last);
            check(last.isVisible() && box.top() >= 0 && box.bottom() < edit->viewport()->height(),
                  what + Str(" 拖到底应显示最后一行，最大值 %1，页长 %2，末行 %3 至 %4，视口 %5")
                             .arg(bar->maximum())
                             .arg(bar->pageStep())
                             .arg(box.top())
                             .arg(box.bottom())
                             .arg(edit->viewport()->height()));
        };
        auto toggle = [&](const QTextBlock &block) {
            auto point = QPoint(gutter->width() - 16, rect(block).center().y());
            check(gutter->rect().contains(point), "加减号应在视口内");
            QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, point);
            flush();
        };
        auto header = doc->findBlockByNumber(head - 1), last = doc->lastBlock();
        page.go(head);
        flush();
        bottom(header, "原版折叠状态");
        auto folded = bar->maximum();
        toggle(header);
        check(last.isVisible() && bar->maximum() > folded + 70,
              Str("展开子程序应立即延长滚动范围 %1 → %2，行数 %3")
                  .arg(folded)
                  .arg(bar->maximum())
                  .arg(doc->lineCount()));
        bottom(last, "展开子程序");
        auto unfolded = bar->maximum();
        page.go(head);
        page.toggleFold();
        flush();
        check(!last.isVisible() && bar->maximum() == folded, "收缩子程序应恢复原滚动范围");
        page.unfoldAll();
        flush();
        check(last.isVisible() && bar->maximum() == unfolded, "全部展开应恢复完整滚动范围");
        bottom(last, "展开所有子程序");
        page.go(last.blockNumber());
        flush();
        auto call = last.previous();
        toggle(call);
        check(bar->maximum() > unfolded, "展开参数也应计入页面高度");
        bottom(last, "展开信息框的四个参数");
        toggle(call);
        check(bar->maximum() == unfolded, "收起参数应恢复滚动范围");
        bottom(last, "收起参数");
        // The caret can be hundreds of lines away when the user scrolls
        // with the mouse. A margin click must leave the header in view.
        page.go(head);
        page.toggleFold();
        page.go(3);
        flush();
        bottom(header, "光标仍在文档开头");
        toggle(header);
        check(last.isVisible() && edit->viewport()->rect().contains(rect(header).center()) &&
                  edit->textCursor().blockNumber() == 2,
              "鼠标展开应留在原阅读位置，不跳回远处的光标");
        bottom(last, "滚动到别处再展开");
        page.go(head);
        page.toggleFold();
        page.showSource(true);
        flush();
        bottom(last, "文本视图显示全文");
        page.showSource(false);
        flush();
        check(!last.isVisible() && bar->maximum() == folded, "切回表格时按折叠状态恢复滚动范围");
        page.go(last.blockNumber() + 1);
        flush();
        bottom(last, "跳转展开子程序");
        symbols.settings.lineGap += 9;
        page.refreshColors();
        flush();
        check(bar->maximum() > unfolded, "增大行距时应重新计算整页可容纳的行数");
        bottom(last, "修改行距");
        check(page.source() == source && !doc->isModified() && !doc->isUndoAvailable(),
              "折叠和滚动不改变源码、撤销栈或保存状态");
        // A restored procedure may fit entirely in the window until its
        // first expansion. Drag the actual thumb without moving the caret.
        Editor shortPage(file,
                         ".版本 2\n.程序集 程序集1\n.子程序 入口\n" + Str("调试输出 (1)\n").repeated(80) +
                             "返回 ()",
                         &symbols);
        shortPage.restoreFolds({{3, 0}});
        shortPage.resize(760, 385);
        shortPage.show();
        flush();
        edit = shortPage.textEdit();
        bar = edit->verticalScrollBar();
        gutter = shortPage.findChild<QWidget *>("lineNumbers");
        auto entry = edit->document()->findBlockByNumber(2);
        auto tail = edit->document()->lastBlock();
        check(!tail.isVisible() && bar->maximum() == 0, "折叠后的短文档应整页可见");
        toggle(entry);
        check(bar->maximum() > 60 && bar->isEnabled(), "从无滚动范围展开到多页");
        dragToEnd(bar);
        check(bar->value() == bar->maximum() && rect(tail).top() >= 0 &&
                  rect(tail).bottom() < edit->viewport()->height(),
              "第一次展开即可把右侧滑块拖到最后一行");
        bar->setValue(0);
        flush();
        toggle(entry);
        check(bar->maximum() == 0 && !tail.isVisible(), "收起唯一子程序后恢复为单页");
        shortPage.hide();
        shortPage.unfoldAll();
        shortPage.resize(760, 255);
        shortPage.show();
        flush();
        bottom(tail, "在后台页展开再切回");
        const auto range = bar->maximum();
        edit->moveCursor(QTextCursor::End);
        edit->insertPlainText(Str("\n调试输出 (2)").repeated(25));
        flush();
        check(bar->maximum() == range + 25, "展开后在末尾继续编辑应增加实际行数");
        bottom(edit->document()->lastBlock(), "展开后追加代码");
        shortPage.undo();
        flush();
        check(bar->maximum() == range && edit->document()->lastBlock().text() == "返回 ()",
              "撤销追加的代码后恢复展开时的滚动范围");
        bottom(edit->document()->lastBlock(), "撤销末尾编辑");
        // Table headers have no corresponding text line. Check different
        // partial rows at the top, including a last block with no newline.
        Str tables = ".版本 2\n";
        for (int i = 0; i < 12; ++i)
            tables +=
                ".DLL命令 测试" + Str::number(i) + ", 整数型, “例子.dll”, “例子”\n.参数 输入, 整数型\n";
        tables.chop(1);
        Editor declarations(file, tables, &symbols);
        declarations.show();
        edit = declarations.textEdit();
        bar = edit->verticalScrollBar();
        for (int height : {194, 205, 231, 287, 320, 428, 500}) {
            declarations.resize(800, height);
            flush();
            bar->setValue(0);
            flush();
            bottom(edit->document()->lastBlock(), "高度不同的声明表格");
            // Laying out a previously unseen block can discover its width
            // and emit another size change after the thumb reached the end.
            auto layout = edit->document()->documentLayout();
            Q_EMIT layout->documentSizeChanged(layout->documentSize());
            flush();
            check(bar->value() == bar->maximum(), Str("二次布局不能把滑块从底端弹回，高度 %1，位置 %2 / %3")
                                                      .arg(height)
                                                      .arg(bar->value())
                                                      .arg(bar->maximum()));
            declarations.resize(780, height);
            flush();
            check(bar->value() == bar->maximum(), "只改变宽度应保留已拖到底的位置");
            declarations.hide();
            flush();
            declarations.show();
            flush();
            check(bar->value() == bar->maximum(), "再次显示同一页应保留已拖到底的位置");
        }
    }
    static void classicInput(CompletionIndex symbols, const Str &file) {
        Str header = ".版本 2\n.程序集 窗口程序集1\n.子程序 试验\n";
        Editor page(file, header + "\n返回 ()\n", &symbols);
        page.resize(880, 580);
        page.show();
        flush();
        QApplication::setActiveWindow(&page);
        auto edit = page.textEdit();
        auto doc = edit->document();
        auto gutter = page.findChild<QWidget *>("lineNumbers");
        auto popup = page.findChild<QTreeWidget *>("completion");
        auto line = [&](int n) {
            return doc->findBlockByNumber(n - 1);
        };
        auto key = [&](Qt::Key k, Qt::KeyboardModifiers mods = Qt::NoModifier) {
            QTest::keyClick(edit, k, mods);
            flush();
        };
        auto type = [&](Str s) {
            QTest::keyClicks(edit, s);
            flush();
        };
        auto y = [&](int n) {
            return edit->cursorRect(QTextCursor(line(n))).center().y();
        };
        auto expand = [&](int y) {
            QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, {gutter->width() - 16, y});
            flush();
        };
        auto snap = [&](const Str &name, QWidget *widget = nullptr) {
            snapshot(name, widget ? widget : &page);
        };
        page.go(4);
        edit->setFocus();
        auto candidate = [&](const Str &name) {
            return QTest::qWaitFor(
                [&] {
                    return popup->isVisible() && popup->currentItem() &&
                           popup->currentItem()->text(0) == name;
                },
                1500);
        };
        for (auto pair : {qMakePair(Str("for"), Str("变量循环")), qMakePair(Str("while"), Str("判断循环")),
                          qMakePair(Str("counter"), Str("计次循环"))}) {
            auto before = page.source();
            type(pair.first);
            key(Qt::Key_Return);
            check(line(4).text().startsWith("." + pair.second + "首 (") && line(5).text() == "    " &&
                      line(6).text() == "." + pair.second + "尾 ()" &&
                      edit->textCursor().block() == line(5),
                  "英文回车生成循环首尾，光标进入缩进后的循环体 " + page.source());
            page.undo();
            flush();
            check(line(4).text() == pair.first, "一次撤销还原英文命令");
            key(Qt::Key_F10);
            key(Qt::Key_Insert);
            check(page.source() == before, "恢复空行");
        }
        type("bq");
        check(candidate("并且"), "输入 bq 弹出补全");
        check(popup->isVisible() && popup->topLevelItemCount() > 1 && popup->columnCount() == 1 &&
                  popup->currentItem()->text(0) == "并且" && !popup->topLevelItem(1)->icon(0).isNull(),
              "自动首拼和图标");
        snap("bq", popup);
        type("1.");
        check(candidate("左边") && line(4).text() == "bq1.", "保留缩写的组件点号提示 " + line(4).text());
        type("bt");
        check(candidate("标题"), "缩写组件的属性提示 " + line(4).text());
        type(" = \"1\"");
        key(Qt::Key_Return);
        check(line(4).text() == "标签1.标题 ＝ “1”" && edit->textCursor().blockNumber() == 4,
              "快速输入整行 " + page.source());
        page.undo();
        flush();
        check(line(4).text().startsWith("bq1.") && doc->blockCount() == 6, "一次撤销回车转换");
        page.redo();
        flush();
        page.go(5);
        type("bq1.ks=jia");
        check(candidate("假"), "赋值的逻辑候选");
        key(Qt::Key_Return);
        check(line(5).text() == "标签1.可视 ＝ 假" && edit->textCursor().blockNumber() == 5,
              "未手选候选按回车提交语句 " + page.source());
        type("jia");
        check(candidate("假"), "逻辑候选");
        key(Qt::Key_Return);
        check(line(6).text() == "假", "直接输入假");
        type("xxk(dwb(1+2))");
        key(Qt::Key_Return, Qt::ShiftModifier);
        auto before = page.source();
        check(line(7).text() == "信息框 (到文本 (1 ＋ 2), 0, , )" && edit->textCursor().blockNumber() == 6,
              "编译当前行保留位置 " + page.source());
        page.go(4);
        int first = y(4), below = y(5);
        expand(first);
        int step = (y(5) - below) / 2;
        check(step >= 14 && step <= 32 && page.source() == before && edit->textCursor().block() == line(4),
              Str("展开赋值保留源码和行号 %1 %2 %3").arg(first).arg(below).arg(y(5)));
        snap("assignment");
        key(Qt::Key_Down);
        key(Qt::Key_Home);
        key(Qt::Key_End, Qt::ShiftModifier);
        check(edit->textCursor().selectedText() == "标签1.标题",
              "参数行内选择左值 " + edit->textCursor().selectedText());
        key(Qt::Key_Tab);
        key(Qt::Key_Home);
        key(Qt::Key_End, Qt::ShiftModifier);
        check(edit->textCursor().selectedText() == "“1”", "Tab 移到右值");
        type("\"");
        check(line(4).text() == "标签1.标题 ＝ \"" && y(5) == below + 2 * step, "未闭合字符串持续同步");
        type("2\"");
        key(Qt::Key_Return);
        check(line(4).text() == "标签1.标题 ＝ “2”" && edit->textCursor().block() == line(5), "提交展开值");
        expand(first);
        check(y(5) == below && page.source() != before, "收起赋值保留修改");
        auto parent = y(7);
        int normal = y(8) - parent;
        page.go(7);
        expand(parent);
        check(y(8) - parent == normal + 4 * step, "信息框展开四个参数");
        key(Qt::Key_Down);
        expand(parent + step);
        key(Qt::Key_Down);
        expand(parent + 2 * step);
        check(y(8) - parent == normal + 7 * step, "递归展开到加法");
        auto point = QPoint(390, parent + 4 * step);
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, point);
        key(Qt::Key_Home);
        key(Qt::Key_End, Qt::ShiftModifier);
        check(edit->textCursor().selectedText() == "2", "单击展开的第二个加数");
        type("25");
        check(line(7).text() == "信息框 (到文本 (1 ＋ 25), 0, , )" && y(8) - parent == normal + 7 * step,
              "多级同步编辑");
        snap("nested");
        page.undo();
        flush();
        check(line(7).text().contains("1 ＋ 2)"), "撤销展开值 " + line(7).text());
        page.redo();
        flush();
        check(line(7).text().contains("1 ＋ 25)"), "重做展开值");
        expand(parent);
        page.go(7);
        key(Qt::Key_End);
        key(Qt::Key_Return);
        type("rgz(bq1.ks=zhen)");
        key(Qt::Key_Return);
        type("jcxhs(5,)");
        key(Qt::Key_Return);
        type("bq1.bt=dwb(1+2)");
        key(Qt::Key_Return, Qt::ShiftModifier);
        check(
            page.source().contains(
                ".如果真 (标签1.可视 ＝ 真)\n    .计次循环首 (5, )\n        标签1.标题 ＝ 到文本 (1 ＋ 2)\n    .计次循环尾 ()\n    \n.如果真结束"),
            "嵌套自动缩进 " + page.source());
        snap("flow");
        auto saved = page.source();
        page.showSource(true);
        flush();
        check(line(13).isVisible() && page.source() == saved, "纯文本源码能直接编辑结束指令");
        page.showSource(false);
        flush();
        check(!line(13).isVisible() && page.source() == saved, "表格视图保留结束指令原文");
        page.go(10);
        key(Qt::Key_K, Qt::ControlModifier);
        check(line(10).text().startsWith("        .禁用 标签1.标题"),
              "屏蔽含有缩进的语句 " + line(10).text());
        key(Qt::Key_M, Qt::ControlModifier);
        check(page.source() == saved, "解除屏蔽恢复语句");
        key(Qt::Key_Insert);
        check(line(10).text() == "        " && line(11).text().contains("标签1.标题"), "Ins 带缩进插入");
        key(Qt::Key_F10);
        check(page.source() == saved, "删除新行");
        page.go(10);
        page.execute(Editor::SwitchBookmark);
        page.go(4);
        page.execute(Editor::NextBookmark);
        check(edit->textCursor().blockNumber() == 9, "跳到书签");
        key(Qt::Key_L, Qt::ControlModifier);
        check(line(4).text().trimmed() == ".局部变量" && edit->textCursor().block() == line(4),
              "在方法头插入变量");
        type("count");
        key(Qt::Key_Tab);
        type("zsx");
        key(Qt::Key_Return);
        check(line(4).text() == ".局部变量 count, 整数型" && line(5).text().trimmed() == ".局部变量",
              "类型转换和连续插入表格 " + page.source());
        key(Qt::Key_F10);
        page.go(5);
        page.wrap("如果真");
        check(page.source().contains(".如果真 ()\n    标签1.标题 ＝ “2”\n.如果真结束"), "将当前行包入分支");
        page.go(5);
        page.wrap("判断开始", true);
        page.execute(Editor::InsertCase);
        check(page.source().contains(
                  ".判断开始 ()\n    标签1.标题 ＝ “2”\n.判断 ()\n    \n.默认\n    \n.判断结束"),
              "转换和增加分支 " + page.source());
        page.go(3);
        key(Qt::Key_Return);
        check(line(4).text().trimmed() == ".参数", "子程序行回车插入参数");
        page.close();

        Editor fast(file, header + "\n", &symbols);
        fast.resize(720, 400);
        fast.show();
        flush();
        QApplication::setActiveWindow(&fast);
        fast.go(4);
        auto quick = fast.textEdit();
        quick->setFocus();
        QTest::keyClicks(quick, "bq1.bt ");
        check(quick->textCursor().block().text() == "bq1.标题", "连续输入时空格补齐当前属性");
        QTest::keyClicks(quick, "=jia");
        QTest::keyClick(quick, Qt::Key_Tab);
        QTest::keyClick(quick, Qt::Key_Return);
        check(quick->textCursor().block().text() == "bq1.标题=假", "不等待提示窗就能用 Tab 和回车选词");
        fast.close();

        Editor shortCall(file, header + "信息框 (“提示”)\n返回 ()\n", &symbols);
        shortCall.resize(700, 400);
        shortCall.show();
        flush();
        QApplication::setActiveWindow(&shortCall);
        edit = shortCall.textEdit();
        doc = edit->document();
        gutter = shortCall.findChild<QWidget *>("lineNumbers");
        shortCall.go(4);
        edit->setFocus();
        flush();
        expand(y(4));
        for (int i = 0; i < 3; ++i)
            key(Qt::Key_Down);
        type("bq1.bt");
        key(Qt::Key_Return);
        check(line(4).text() == "信息框 (“提示”, , 标签1.标题)",
              "省略参数写入和缩写补全 " + shortCall.source());
        key(Qt::Key_Up);
        key(Qt::Key_Home);
        key(Qt::Key_End, Qt::ShiftModifier);
        QInputMethodEvent ime;
        ime.setCommitString("“中文标题”");
        QApplication::sendEvent(edit, &ime);
        flush();
        check(line(4).text() == "信息框 (“提示”, , “中文标题”)",
              "展开区输入法和选中替换 " + line(4).text());
        shortCall.go(4);
        key(Qt::Key_End);
        type(" ");
        check(y(5) - y(4) == normal, "直接改父行收起下级");
        shortCall.close();

        Editor math(file, header + "数值 ＝ 2 × 3\n返回 ()\n", &symbols);
        math.resize(740, 400);
        math.show();
        flush();
        QApplication::setActiveWindow(&math);
        edit = math.textEdit();
        doc = edit->document();
        gutter = math.findChild<QWidget *>("lineNumbers");
        math.go(4);
        edit->setFocus();
        flush();
        expand(y(4));
        key(Qt::Key_Down);
        key(Qt::Key_Down);
        key(Qt::Key_Return, Qt::AltModifier);
        key(Qt::Key_Down);
        key(Qt::Key_Down);
        key(Qt::Key_A, Qt::ControlModifier);
        check(edit->textCursor().selectedText() == "3", "选中展开参数");
        key(Qt::Key_Right, Qt::ShiftModifier);
        check(edit->textCursor().selectedText() == "3", "扩展选择不会超出参数");
        math.pasteText("1+\n2");
        key(Qt::Key_Return, Qt::ShiftModifier);
        check(line(4).text() == "数值 ＝ 2 × (1 ＋ 2)", "替换参数保持运算优先级 " + math.source());
        math.close();

        Editor list(file, header + "值 ＝ 1 ＋ 2 ＋ 3\n返回 ()\n", &symbols);
        list.resize(600, 320);
        list.show();
        flush();
        QApplication::setActiveWindow(&list);
        edit = list.textEdit();
        doc = edit->document();
        gutter = list.findChild<QWidget *>("lineNumbers");
        list.go(4);
        edit->setFocus();
        flush();
        expand(y(4));
        key(Qt::Key_Down);
        auto initial = list.source();
        key(Qt::Key_Insert);
        check(initial == list.source(), "固定参数不能新增行");
        key(Qt::Key_Down);
        key(Qt::Key_Return, Qt::AltModifier);
        key(Qt::Key_Down);
        key(Qt::Key_Down);
        auto height = y(5) - y(4);
        key(Qt::Key_Insert);
        check(y(5) - y(4) > height && line(4).text() == "值 ＝ 1 ＋  ＋ 2 ＋ 3",
              "在可变参数前插入一格 " + list.source());
        type("10");
        key(Qt::Key_Return, Qt::ShiftModifier);
        check(line(4).text() == "值 ＝ 1 ＋ 10 ＋ 2 ＋ 3", "新增加数 " + list.source());
        key(Qt::Key_F10);
        check(list.source() == initial && y(5) - y(4) == height, "删除多余参数及运算符 " + list.source());
        list.undo();
        flush();
        check(line(4).text() == "值 ＝ 1 ＋ 10 ＋ 2 ＋ 3" && y(5) - y(4) > height,
              "撤销后恢复参数树 " + list.source());
        list.redo();
        flush();
        check(list.source() == initial && y(5) - y(4) == height, "重做后恢复参数树");
        list.go(4);
        for (int n = 0; n < 5; ++n)
            key(Qt::Key_Down);
        key(Qt::Key_Return);
        type("4");
        check(line(4).text() == "值 ＝ 1 ＋ 2 ＋ 3 ＋ 4", "在末项回车追加参数 " + list.source());
        list.resize(600, 176);
        flush();
        for (int n = 5; n <= 24; ++n) {
            key(Qt::Key_Return);
            type(Str::number(n));
        }
        auto caret = edit->inputMethodQuery(Qt::ImCursorRectangle).toRect();
        check(line(4).text().endsWith(" ＋ 23 ＋ 24") &&
                  edit->viewport()->geometry().contains(caret.center()),
              Str("长参数列表随光标翻页 %1 %2 ").arg(caret.y()).arg(edit->height()) + list.source());
        key(Qt::Key_PageUp);
        key(Qt::Key_A, Qt::ControlModifier);
        check(edit->textCursor().selectedText().toInt() > 0 &&
                  edit->textCursor().selectedText().toInt() < 24,
              "展开区向上翻页 " + edit->textCursor().selectedText());
        list.close();
    }
    static void projectLifecycle(const Str &path, const Str &folder) {
        Workbench w;
        w.show();
        flush();
        QApplication::setActiveWindow(&w);
        auto close = w.findChild<QAction *>("closeProject");
        auto empty = [&] {
            return !w.projectOpen && !w.editor() && !w.designer() && !w.docs->count() &&
                   w.project.files.isEmpty() && w.path.isEmpty() && !w.modified && !w.reindex.isActive() &&
                   !w.files->count() && !w.procedures->count() && !w.program->topLevelItemCount() &&
                   !w.libraries->topLevelItemCount() && !w.props->rowCount() && !w.runAction->isEnabled() &&
                   !w.buildAction->isEnabled() && !close->isEnabled() && w.windowTitle() == "易语言";
        };
        check(close && empty(), "空白启动，没有默认项目或活动的编译动作");
        auto drag = [&](QWidget *target, const QStringList &paths) {
            QMimeData data;
            QList<QUrl> urls;
            for (auto &p : paths)
                urls.append(QUrl::fromLocalFile(p));
            data.setUrls(urls);
            QDragEnterEvent enter({8, 8}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &enter);
            if (!enter.isAccepted())
                return false;
            QDropEvent drop({8, 8}, Qt::CopyAction, &data, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(target, &drop);
            flush();
            return drop.isAccepted() && drop.dropAction() == Qt::CopyAction;
        };
        auto respond = [&](QDialogButtonBox::StandardButton button) {
            QTimer::singleShot(0, &w, [button] {
                auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!d)
                    return;
                auto buttons = d->findChild<QDialogButtonBox *>();
                if (d->objectName() == "saveChanges" && buttons && buttons->button(button))
                    buttons->button(button)->click();
                else
                    d->reject();
            });
        };
        auto legacy = QDir(folder).filePath("拖入.E");
        auto standalone = QDir(folder).filePath("单独源码.ECC");
        saveFile(legacy, encodeLegacy(Project::create("测试", false), libraryPath()));
        saveFile(standalone, ".版本 2\n.程序集 独立\n.子程序 入口\n返回 ()\n");
        check(!drag(w.docs, {path, legacy}) && !drag(w.docs, {path + ".missing"}) && empty(),
              "忽略多文件及无效拖放");
        check(drag(w.docs, {folder}) && w.editor() && w.path == path && close->isEnabled() &&
                  w.runAction->isEnabled(),
              "单工程目录拖到空白区域");
        auto original = w.editor();
        auto view = original->textEdit()->viewport();
        original->textEdit()->appendPlainText("' 正在编辑");
        auto changed = original->source();
        check(drag(view, {path}) && w.editor() == original && w.modified && original->source() == changed,
              "重复拖入当前工程不替换编辑器");
        respond(QDialogButtonBox::Cancel);
        check(!drag(view, {legacy}) && w.editor() == original && original->source() == changed,
              "拖放取消后保留更改");
        respond(QDialogButtonBox::Cancel);
        close->trigger();
        flush();
        check(w.editor() == original && w.modified, "取消关闭工程");
        respond(QDialogButtonBox::Discard);
        check(drag(view, {legacy}) && w.editor() && w.path == legacy && !w.modified &&
                  !w.editor()->source().contains("file:"),
              "拖入原版程序时不粘贴路径");
        auto line = w.editor()->textEdit()->document()->find("返回").blockNumber() + 1;
        w.editor()->go(line);
        w.editor()->toggleBreakpoint();
        w.rememberPosition();
        check(line > 0 && w.editor()->breakpoints().contains(line) && !w.history.isEmpty(),
              "关闭前设置断点及跳转历史");
        close->trigger();
        flush();
        check(empty() && w.history.isEmpty() && w.breakpoints.isEmpty() && w.isVisible(),
              "关闭项目，保留 IDE 主窗口");
        check(drag(&w, {standalone}) && w.path == standalone && w.editor(), "关闭后可拖入单个源码文件");
        w.setProject(w.project, w.path);
        check(w.path == standalone && w.canSaveSingleSource(), "重载工程时保留传入的当前路径");
        for (auto key : {"模块", "宏定义", "依赖位置"}) {
            w.project.index[key] =
                Str(key) == "模块" ? QJsonValue(List{"示例.ec"}) : QJsonValue(Json{{"A", "1"}});
            check(!w.canSaveSingleSource(), Str("单文件另存为工程以保留") + key);
            w.project.index.remove(key);
        }
        w.editor()->textEdit()->appendPlainText("' 确认保存");
        respond(QDialogButtonBox::Save);
        close->trigger();
        flush();
        check(empty() && readFile(standalone).endsWith("确认保存"), "关闭项目可保存修改");
        check(drag(w.docs, {path}) && w.path == path && w.editor(), "从空白窗口拖入工程文件");
        w.hide();
    }
    static void unitNavigation() {
        auto p = Project::create("窗口与源码");
        auto first = p.paths("窗口").first(), file = p.paths("源码").first();
        auto form = json(readFile("examples/窗口问候/窗口/_启动窗口.efrm"));
        p.files[first] = dump(form);
        form["名称"] = "第二窗口";
        form["程序集"] = "窗口程序集2";
        auto second = Str("窗口/第二窗口.efrm");
        p.add("窗口", second, dump(form));
        const Str source = R"ecc(.版本 2
.程序集 工具
.子程序 准备
返回 ()
.程序集   窗口程序集1, , , 第一窗口
.子程序 _按钮1_被单击
标签1.标题 ＝ “甲”
.程序集 窗口程序集2, , , 第二窗口
.子程序 _按钮1_被单击
标签1.标题 ＝ “乙”
.子程序 更新标签
返回 ()
.类 尾部
.子程序 方法
返回 ()
)ecc";
        const Str path = "源码/合并后的源码.ecc";
        p.files.remove(file);
        p.index["源码"] = List{};
        p.add("源码", "源码/声明.ecc", ".版本 2\n.全局变量 计数, 整数型\n");
        p.add("源码", path, source.toUtf8());
        Workbench w;
        w.setProject(p, {});
        w.show();
        flush();
        auto code = w.editor();
        auto line = [&] {
            return code->textEdit()->textCursor().blockNumber() + 1;
        };
        check(w.currentFile() == path && code && line() == 5 && w.files->currentText() == "窗口程序集1" &&
                  w.procedures->count() == 1,
              "按窗口程序集名定位，跳过全局声明和同文件内其他程序集");
        w.activate(second);
        w.designer()->select(0);
        w.goToEvent("被单击");
        flush();
        check(w.editor() == code && line() == 9 && w.files->currentText() == "窗口程序集2" &&
                  w.procedures->count() == 2 && code->source() == source,
              "双击同名控件时定位本窗口的已有事件");
        code->go(12);
        check(w.procedures->currentText() == "更新标签", "光标跨方法时更新子程序列表");
        code->go(10);
        QTest::keyClick(code->textEdit(), Qt::Key_Right);
        auto pos = code->textEdit()->textCursor().position();
        code->definition();
        flush();
        check(w.currentFile() == second && w.designer() && w.designer()->selectedIndex() == 1,
              "跳到定义时选中本窗口的标签组件");
        w.returnToPosition();
        check(w.editor() == code && code->textEdit()->textCursor().position() == pos,
              "从设计器回到原始代码位置");
        w.formView();
        check(w.currentFile() == second, "程序集包含备注时切换到对应的窗口");
        w.designer()->select(1);
        w.goToEvent("被单击");
        flush();
        auto edited = code->source();
        check(edited.contains(".子程序 _标签1_被单击\n\n.类 尾部") && code->currentUnit() == "窗口程序集2",
              "新事件在指定程序集末尾插入 " + edited);
        code->undo();
        flush();
        check(code->source() == source, "一次撤销新增事件");
        w.refreshIndex();
        auto i = w.files->findText("工具");
        check(i >= 0, "下拉框可选择同一文件的其他程序集");
        w.files->setCurrentIndex(i);
        w.files->activated(i);
        check(line() == 2 && w.procedures->count() == 1 && w.procedures->currentText() == "准备",
              "从下拉框切换程序集");
        code->selectMethod("新命令");
        check(code->source().contains(".子程序 新命令\n\n.程序集   窗口程序集1"), "在当前程序集插入子程序");
        code->undo();
        flush();
        w.hide();
        auto empty = Project::create("空窗口");
        empty.files[empty.paths("源码").first()] = ".版本 2\n.程序集 窗口程序集1\n";
        empty.add("源码", "源码/执行.ecc",
                  ".版本 2\n.程序集 执行\n.子程序 _启动子程序, 整数型\n返回 (0)\n");
        w.setProject(empty, {});
        check(w.editor() && w.editor()->currentUnit() == "执行",
              "存在空窗口程序集时优先打开有代码的启动程序集");
        w.activate(empty.paths("窗口").first());
        w.codeView();
        check(w.editor()->currentUnit() == "窗口程序集1", "用户主动切换时仍能编辑空窗口程序集");
        empty.files[empty.paths("源码").first()] += ".子程序 _按钮1_被单击\n返回 ()\n";
        w.setProject(empty, {});
        check(w.editor()->currentUnit() == "执行", "同时存在启动子程序和窗口事件时默认进入启动程序集");
    }
    static void horizontalNavigation() {
        auto p = Project::create("横向定位", false);
        const auto main = p.paths("源码").first();
        p.files[main] += "\n.程序集 第二页\n.子程序 测试\n' " + Bytes(420, 'w') + "\n";
        const Str names = "源码/常量.ecc";
        Str declarations = ".版本 2\n";
        for (int i = 0; i < 100; ++i)
            declarations += Str(".常量 项目%1, “内容”, , ").arg(i) + Str(240, 'W') + "\n";
        p.add("源码", names, declarations.toUtf8());
        Workbench w;
        w.setProject(p, {});
        w.resize(930, 640);
        w.show();
        flush();
        w.activate(names);
        flush();
        auto page = w.editor();
        auto edit = page->textEdit();
        auto x = edit->horizontalScrollBar(), y = edit->verticalScrollBar();
        check(x->maximum() > 100 && x->value() == 0,
              Str("首次打开宽常量表时应看到完整首列  x=%1/%2").arg(x->value()).arg(x->maximum()));
        page->go(56);
        flush();
        const auto top = y->value(), pos = edit->textCursor().position();
        x->setValue(96);
        flush();
        check(top > 0 && x->value() == 96, "查看宽表时可以独立横向滚动");
        w.activate(main);
        flush();
        w.docs->setCurrentWidget(page);
        flush();
        check(x->value() == 0 && y->value() == top && edit->textCursor().position() == pos,
              Str("切回常量表应显示首列，保留行和光标  x=%1 y=%2/%3")
                  .arg(x->value())
                  .arg(y->value())
                  .arg(top));
        w.activate(main);
        flush();
        auto code = w.editor()->textEdit();
        code->horizontalScrollBar()->setValue(90);
        flush();
        check(code->horizontalScrollBar()->value() == 90, "程序集有足够的横向滚动空间");
        w.activate(main, 6);
        flush();
        check(code->horizontalScrollBar()->value() == 0 && w.editor()->currentUnit() == "第二页" &&
                  !w.modified,
              "同一文件内切换程序集也从最左边显示");
    }
    static void mouseNavigation(const Str &path) {
        Workbench w;
        w.symbols.settings = EditorSettings{};
        // Qt's offscreen screen has only 400 logical pixels at 2x. Keep
        // the fixture's source and expanded argument targets in view.
        w.resize(980, 640);
        w.open(path);
        w.show();
        flush();
        QApplication::setActiveWindow(&w);
        auto code = w.editor();
        auto edit = code->textEdit();
        auto source = code->source();
        auto hit = [](Editor *e, int n, const Str &word) {
            auto edit = e->textEdit();
            auto b = edit->document()->findBlockByNumber(n - 1);
            auto i = b.text().indexOf(word);
            check(i >= 0, "测试用标识符 " + word);
            QTextCursor c(b);
            c.setPosition(b.position() + i);
            auto left = edit->cursorRect(c);
            c.setPosition(c.position() + word.size());
            return QPoint((left.x() + edit->cursorRect(c).x()) / 2, left.center().y());
        };
        auto jump = [&](QPlainTextEdit *target, QPoint pt) {
            auto bounds = target->viewport()->rect();
            check(bounds.contains(pt), Str("跳转目标 (%1,%2) 超出编辑区 %3×%4")
                                           .arg(pt.x())
                                           .arg(pt.y())
                                           .arg(bounds.width())
                                           .arg(bounds.height()));
            QTest::mouseClick(target->viewport(), Qt::LeftButton, Qt::ShiftModifier, pt);
            check(!target->textCursor().hasSelection(), "Shift 单击不从前一个插入点延伸选区");
            QTest::mouseDClick(target->viewport(), Qt::LeftButton, Qt::ShiftModifier, pt);
            flush();
        };
        auto back = [&] {
            QTest::keyClick(w.editor()->textEdit(), Qt::Key_J, Qt::ControlModifier);
            flush();
        };
        const Str call = "生成问候语";
        auto definition = [&] {
            check(w.editor() != code &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + call),
                  "Shift 双击跳到另一个源码文件中的实现");
        };
        code->go(5);
        flush();
        auto point = hit(code, 4, call);
        QTest::mouseMove(edit->viewport(), point);
        flush();
        check(edit->viewport()->cursor().shape() == Qt::ArrowCursor, "代码编辑区默认使用箭头指针");
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ShiftModifier, point);
        check(!edit->textCursor().hasSelection() && code->currentWord() == call && w.history.isEmpty(),
              "Shift 单击跨行移动光标，等待双击再跳转");
        QTest::keyClick(edit, Qt::Key_Right, Qt::ShiftModifier);
        check(edit->textCursor().selectedText().size() == 1, "Shift 加方向键仍可选择字符");
        jump(edit, point);
        definition();
        auto other = w.editor();
        jump(other->textEdit(), hit(other, 6, "名字"));
        check(other->textEdit()->textCursor().block().text().startsWith(".参数 名字"),
              "定位到当前子程序的参数");
        back();
        check(w.editor() == other && other->textEdit()->textCursor().blockNumber() == 5, "跳回参数引用");
        back();
        check(w.editor() == code && code->currentWord() == call && !edit->textCursor().hasSelection(),
              "跳回调用位置时光标未选中任何字符");
        code->showSource(true);
        flush();
        jump(edit, hit(code, 4, call));
        definition();
        back();
        check(w.editor() == code && code->currentIndex() == 1, "源码视图也能跳转并返回");
        code->showSource(false);
        code->go(4);
        code->execute(Editor::ExpandParameters);
        flush();
        QTest::keyClick(edit, Qt::Key_Down);
        QTest::keyClick(edit, Qt::Key_Tab);
        flush();
        auto arg =
            edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center() - edit->viewport()->pos();
        arg.rx() += edit->fontMetrics().horizontalAdvance(call) / 2;
        jump(edit, arg);
        definition();
        back();
        check(w.editor() == code && code->location().argument == 1 && code->currentWord() == call,
              "跳回展开参数中原来的词");
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::ControlModifier, arg);
        flush();
        definition();
        back();
        code->go(4);
        code->execute(Editor::ExpandParameters);
        flush();
        jump(edit, hit(code, 5, "再问候一次"));
        check(w.editor() == code && w.history.isEmpty() && code->source() == source,
              "双击字符串不会跳转或修改程序");
        QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::AltModifier, hit(code, 4, call));
        flush();
        auto marks = edit->extraSelections();
        check(marks.size() == 1 && marks[0].cursor.selectedText() == call, "Alt 双击高亮鼠标所指的单词");
        QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::AltModifier, hit(code, 4, call));
        flush();
        check(edit->extraSelections().isEmpty(), "再次高亮时取消标记");
        w.hide();
    }
    static void rangeProperties() {
        Workbench w;
        auto app = Project::create("位置控件");
        auto file = app.paths("窗口").first();
        w.setProject(app, {});
        w.activate(file);
        w.show();
        flush();
        auto page = w.designer();
        check(page, "位置控件设计器");
        auto row = [&](const Str &key) {
            for (int i = 0; i < w.props->rowCount(); ++i)
                if (w.props->item(i, 0)->text() == key)
                    return i;
            check(false, "缺少位置属性 " + key);
            return -1;
        };
        auto pick = [&](const Str &key, int i, const Str &label) {
            auto choices = qobject_cast<QComboBox *>(w.props->cellWidget(row(key), 1));
            check(choices && choices->itemText(i) == label, "原版选项 " + key);
            choices->setCurrentIndex(i);
            choices->activated(i);
            flush();
        };
        auto edit = [&](const Str &key, int value) {
            auto item = w.props->item(row(key), 1);
            check(item && item->flags().testFlag(Qt::ItemIsEditable), "可输入位置属性 " + key);
            item->setText(Str::number(value));
            flush();
            check(page->selected().value(key).toInt() == value, "整数位置属性 " + key);
        };
        page->add("横向滚动条", {8, 8, 210, 20});
        pick("允许拖动跟踪", 0, "假");
        edit("行改变值", 2);
        edit("页改变值", 12);
        edit("位置", 5);
        page->add("纵向滚动条", {312, 8, 18, 150});
        check(page->selected().value("最大位置").toInt() == 100, "滚动条默认范围");
        page->add("滑块条", {8, 40, 210, 56});
        pick("刻度类型", 3, "3. 双向");
        pick("允许选择", 1, "真");
        edit("单位刻度值", 2);
        edit("首选择位置", 3);
        edit("选择长度", 4);
        page->add("进度条", {8, 108, 210, 22});
        pick("边框", 5, "5. 单线边框式");
        pick("显示方式", 1, "1. 连续");
        pick("方向", 1, "1. 纵向");
        edit("位置", 52);
        auto before = page->data();
        bool seen = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto horizontal = dialog->findChild<QScrollBar *>("横向滚动条1");
            auto vertical = dialog->findChild<QScrollBar *>("纵向滚动条1");
            auto slider = dialog->findChild<QSlider *>("滑块条1");
            auto progress = dialog->findChild<QProgressBar *>("进度条1");
            if (horizontal && vertical && slider && progress) {
                QTest::keyClick(horizontal, Qt::Key_Right);
                QTest::keyClick(horizontal, Qt::Key_PageDown);
                seen = horizontal->value() == 19 && !horizontal->hasTracking() &&
                       vertical->orientation() == Qt::Vertical &&
                       slider->tickPosition() == QSlider::TicksBothSides && slider->tickInterval() == 2 &&
                       progress->orientation() == Qt::Vertical && progress->value() == 52;
            }
            dialog->accept();
        });
        page->preview();
        flush();
        check(seen && page->data() == before, "控件预览响应按键且不改动设计值");
        auto encoded = encodeLegacy(w.project, {});
        auto restored = decodeLegacy(encoded, {});
        auto items = json(restored.files.value(restored.paths("窗口").first()))["组件"].toArray();
        check(items.at(0).toObject()["位置"] == 5 && items.at(2).toObject()["选择长度"] == 4 &&
                  items.at(3).toObject()["显示方式"] == 1 && encodeLegacy(restored, {}) == encoded,
              "位置控件 .e 设计参数往返");
        w.hide();
    }
#include "ui_datasource.hpp"
    static void builtinNavigation() {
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
            check(
                nativeDefinitionMatches(target.file, files.value(target.file), target.symbol, target.line),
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
            check(verify(core, op).file.endsWith("/preferences.cpp"),
                  "两代应用配置命令都应定位到程序设置实现");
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
    static void sourceModuleNavigation() {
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
        QTest::mouseDClick(edit->viewport(), Qt::LeftButton, Qt::ShiftModifier,
                           edit->cursorRect(c).center());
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
    static void libraryNavigation() {
        QTemporaryDir temp;
        check(temp.isValid(), "支持库源码测试目录");
        auto app = temp.filePath("主程序.ecc"), source = temp.filePath("运算.ecc");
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
        Workbench w;
        w.open(app, false);
        w.symbols.reset(w.project, {lib});
        w.show();
        flush();
        QApplication::setActiveWindow(&w);
        auto caller = w.editor();
        auto initial = w.project;
        auto locate = [&](int line, const Str &word) {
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
        };
        auto ctrl = [&](Qt::Key key) {
            QTest::keyClick(w.editor()->textEdit(), key, Qt::ControlModifier);
            flush();
        };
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

        saveFile(app, ".版本 2\n.支持库 cncnv\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "调试输出 (内码转换 (“测试”, 0))\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 iconv\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "调试输出 (编码转换 (到字节集 (“跨平台”), #编码_GBK, #编码_UTF_8))\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        auto browseTree = [&](const Str &owner, const Str &word, bool click = false) {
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
        };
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
        auto librarySource = wrapper->source();
        auto lineOf = [&](const Str &needle) {
            int pos = librarySource.indexOf(needle);
            check(pos >= 0, "支持库实现中找不到 " + needle);
            return librarySource.left(pos).count('\n') + 1;
        };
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
        saveFile(app, ".版本 2\n.支持库 EXMLParser\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 树, XML树\n返回 (取字节集长度 (树.取XML数据 ()))\n");
        w.open(app, false);
        caller = w.editor();
        locate(6, "取XML数据");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("EXMLParser/取值.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 XML树_取XML数据,"),
            "XML树的成员命令应定位到易语言源码");
        librarySource = w.editor()->source();
        locate(lineOf("数据 ＝ XML_生成文档"), "XML_生成文档");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("EXMLParser/文档.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 XML_生成文档,"),
              "XML树两种导出方式共用文档格式处理");
        librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 EDataStructure\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 堆, 栈\n.局部变量 队, 队列\n.局部变量 数据, 节点\n"
                      "堆.弹出 (数据)\n队.弹出 (数据)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 eCalc\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 运算, 矩阵运算\n.局部变量 输入, 双精度小数型, , \"2,3\"\n"
                      "返回 (取数组成员数 (运算.矩阵转置 (输入)))\n");
        w.open(app, false);
        caller = w.editor();
        locate(7, "矩阵转置");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("eCalc/矩阵.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(
                      ".子程序 矩阵运算_矩阵转置,"),
              "矩阵的数组返回方法可定位到易语言实现");
        librarySource = w.editor()->source();
        locate(lineOf(".如果真 (矩阵_有效 (实数矩阵)"), "矩阵_有效");
        ctrl(Qt::Key_B);
        check(w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 矩阵_有效,"),
              "可继续查看矩阵的维度检查");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && caller->currentWord() == "矩阵转置" && !w.modified,
              "从矩阵操作返回原调用");
        saveFile(app, ".版本 2\n.支持库 console\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 屏, 控制台对象\n屏.输出 (, , , , , “示例”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        locate(6, "输出");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("console/控制台.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 控制台对象_输出,"),
            "控制台输出可查看默认颜色和坐标规则");
        librarySource = w.editor()->source();
        locate(lineOf("返回 (平台终端写出"), "平台终端写出");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("/console.cpp") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_terminal_output("),
              "从控制台源库定位到终端写入");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从终端写入返回调用位置");
        saveFile(app, ".版本 2\n.支持库 shell\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "进度复制文件 (“目录”, “名称甲”, “名称乙”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        auto category = [&](const Str &word) {
            const auto items = w.libraries->findItems(word, Qt::MatchExactly | Qt::MatchRecursive);
            for (auto *entry : items)
                if (entry->parent() && w.libraryCommands.contains(entry))
                    return entry->parent()->text(0);
            return Str{};
        };
        check(category("创建快捷方式") == "快捷方式操作" && category("进度复制文件") == "文件操作" &&
                  category("取特定目录") == "杂类",
              "支持库树按原版分组显示 shell 的全局命令");
        locate(5, "进度复制文件");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("shell/文件与目录.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 进度复制文件,"),
              "文件操作跳转至支持库源码");
        librarySource = w.editor()->source();
        locate(lineOf("平台传送文件 (目的目录, 源文件, 假)"), "平台传送文件");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/desktop.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_desktop_transfer("),
              "复制和移动共用文件操作实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从文件操作返回工程");
        saveFile(app, ".版本 2\n.支持库 EInterProcess\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 收件, 邮槽服务器\n.局部变量 发件, 邮槽客户机\n"
                      "收件.创建 (“测试”)\n发件.创建 (“.”, “测试”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 EThread\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "启动线程 (＆工作)\n返回 (0)\n.子程序 工作\n");
        w.open(app, false);
        caller = w.editor();
        locate(5, "启动线程");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("EThread/线程与许可.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 启动线程,"),
              "跳转到启动线程的源码");
        librarySource = w.editor()->source();
        locate(lineOf("返回 (平台启动线程 (欲执行的子程序, 参数数据, ))"), "平台启动线程");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/threads.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_thread_start("),
              "跳转到线程注册与自动回收实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从线程实现返回调用处");
        saveFile(app, ".版本 2\n.支持库 CnCalendar\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "返回 (取农历年总天数 (2024))\n");
        w.open(app, false);
        caller = w.editor();
        check(category("取农历年总天数") == "农历日期处理", "混合支持库保留日期命令分类");
        locate(5, "取农历年总天数");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("CnCalendar/农历换算.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 取农历年总天数,"),
              "从混合控件库跳转到农历年天数的计算");
        librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 Figures\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 画面, 图形操作接口\n画面.置边线 (, 0)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        locate(6, "置边线");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("Figures/位置和线条.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(
                      ".子程序 图形操作接口_置边线,"),
              "从图形方法进入易语言实现");
        librarySource = w.editor()->source();
        locate(lineOf("返回 (平台图形置边线"), "平台图形置边线");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/figures.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_figure_set_line("),
              "图形操作接口继续跳转到绘制属性更新");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从图形实现返回调用处");
        saveFile(app, ".版本 2\n.支持库 dp1\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "返回 (取字节集长度 (压缩数据 ({1,2})))\n");
        w.open(app, false);
        caller = w.editor();
        check(category("压缩数据") == "数据压缩解压" && category("取数据摘要") == "数据完整性校验",
              "数据操作的原版命令分类");
        locate(5, "压缩数据");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("dp1/数据处理.ecc") &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 压缩数据,"),
              "从压缩命令跳转到原版包头和长度处理");
        librarySource = w.editor()->source();
        locate(lineOf("压缩块 ＝ 平台压缩ZLIB"), "平台压缩ZLIB");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/data.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_zlib_compress("),
              "跳转到原生数据压缩实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从压缩实现返回调用处");
        saveFile(app, ".版本 2\n.支持库 spec\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "取文本_属性设置 (, , , “@”)\n调试输出 (取文本 (“@s”, 1))\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 EVectorAFrame\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 按钮图元, 矢量按钮\n.局部变量 图元, 矢量图形\n"
                      "按钮图元.置可视 (假)\n图元.置可视 (, 假)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        for (int line : {7, 8}) {
            locate(line, "置可视");
            ctrl(Qt::Key_B);
            check(
                w.currentFile().endsWith("EVectorAFrame/元件属性.ecc") &&
                    w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 精灵_置可视,"),
                "矢量按钮和图形按原版共享编号跳到相同的实现");
            librarySource = w.editor()->source();
            locate(lineOf("返回 (平台矢量元件置可视"), "平台矢量元件置可视");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith("libs/vectorframe.cpp") &&
                      w.editor()->textEdit()->textCursor().block().text().contains("e_vec_set_visible("),
                  "共享元件方法继续跳转到原生实现");
            ctrl(Qt::Key_J);
            ctrl(Qt::Key_J);
            check(w.editor() == caller && !w.modified, "从矢量元件实现返回调用处");
        }
        saveFile(app, ".版本 2\n.支持库 eOALib\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 页面, 页面接口\n.局部变量 图元, 对象接口\n"
                      "页面.取大小 ()\n图元.取大小 (“矩形”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        for (int line : {7, 8}) {
            const Str type = line == 7 ? "页面" : "对象";
            locate(line, "取大小");
            ctrl(Qt::Key_B);
            check(w.currentFile().endsWith(line == 7 ? "eOALib/页面设置.ecc" : "eOALib/对象操作.ecc") &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + type +
                                                                                     "接口_取大小,"),
                  "根据办公接口区分大小查询");
            librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 iext2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 图片组, 字节集\n删除图片组图片 (图片组, 0)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        check(category("删除图片组图片") == "图片组处理" && category("RTF到纯文本") == "文档格式转换",
              "扩展界面库二保留两种全局命令分类");
        locate(6, "删除图片组图片");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("iext2/图片组.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 删除图片组图片,"),
              "从图片组操作进入默认参数处理");
        librarySource = w.editor()->source();
        locate(lineOf("返回 (平台删除图片组图片"), "平台删除图片组图片");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/images.cpp") &&
                  w.editor()->textEdit()->textCursor().block().text().contains("e_image_group_remove("),
              "定位图片组删除操作的平台实现");
        ctrl(Qt::Key_J);
        ctrl(Qt::Key_J);
        check(w.editor() == caller && !w.modified, "从图片组实现返回调用处");
        saveFile(app, ".版本 2\n.支持库 mysql\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "到尾行 (0)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        locate(5, "到尾行");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("mysql/记录集.ecc") && w.editor()->textEdit()->isReadOnly() &&
                  w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 到尾行,"),
              "跳转到 MySQL 尾行定位");
        librarySource = w.editor()->source();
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
            librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 commobj\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 字串, 快速文本对象\n.局部变量 数据, 快速字节集对象\n"
                      "字串.添加 (“文字”, 1)\n数据.添加 ({1, 2}, 3)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        for (int line : {7, 8}) {
            locate(line, "添加");
            ctrl(Qt::Key_B);
            const Str kind = line == 7 ? "快速文本" : "快速字节集";
            check(w.currentFile().endsWith("commobj/" + kind + ".ecc") &&
                      w.editor()->textEdit()->isReadOnly() &&
                      w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 " + kind +
                                                                                     "对象_添加,"),
                  "通用对象同名的添加命令按实例类型定位");
            librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 iext3\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 菜, 卷帘式菜单\n.局部变量 页, 高级选择夹\n"
                      "菜.加入菜单 (“文件”)\n页.加入子夹 (“编辑”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 Exmlrpc\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 服务端, 远程服务\n.局部变量 客户端, 请求客户端\n"
                      "服务端.取消息类型 (1)\n客户端.取消息类型 (1)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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

        saveFile(app, ".版本 2\n.支持库 ogrelib\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 光, 灯光\n光.漫射光颜色.红色 ＝ 1\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        saveFile(app, ".版本 2\n.支持库 internet\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n"
                      "调试输出 (取文本长度 (“甲”))\nHTTP读文件 (“”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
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
        librarySource = builtIn->source();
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
        librarySource = w.editor()->source();
        locate(lineOf("返回 (平台HTTP读取"), "平台HTTP读取");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("internet.cpp"), "互联网支持库源文件能查看平台实现");
        librarySource = w.editor()->source();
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
        saveFile(app, ".版本 2\n.支持库 eDB\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n"
                      ".局部变量 数据, 记录集\n数据.保存到ADTG (“示例.adtg”)\n返回 (0)\n");
        w.open(app, false);
        caller = w.editor();
        locate(6, "保存到ADTG");
        ctrl(Qt::Key_B);
        check(
            w.currentFile().endsWith("eDB/记录集.ecc") && w.editor()->textEdit()->isReadOnly() &&
                w.editor()->textEdit()->textCursor().block().text().startsWith(".子程序 记录集_保存到ADTG"),
            "数据库先打开同版本易语言实现 " + w.hint->toPlainText());
        librarySource = w.editor()->source();
        locate(lineOf("平台记录集保存到ADTG"), "平台记录集保存到ADTG");
        ctrl(Qt::Key_B);
        check(w.currentFile().endsWith("libs/edb.cpp"),
              "从数据库命令跳转到实际原生入口 " + w.hint->toPlainText());
        librarySource = w.editor()->source();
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
        w.open("examples/源码支持库/示例.eproj", false);
        caller = w.editor();
        librarySource = caller->source();
        auto exampleLine = lineOf("编码为UTF8行 (");
        locate(exampleLine, "编码为UTF8行");
        ctrl(Qt::Key_B);
        auto encoding = w.editor();
        check(encoding != caller && w.currentFile().endsWith("可移植文本/编码.ecc") &&
                  encoding->textEdit()->isReadOnly(),
              "示例工程定位第三方库的公开命令 " + w.hint->toPlainText());
        librarySource = encoding->source();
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
    static void supportProject() {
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
        client.files[client.paths("源码").first()].replace("返回 (0)",
                                                           "调试输出 (命令1 () ＋ 42)\n返回 (0)");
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
                  QDir::isRelativePath(references().at(0).toString()) &&
                  w.dependencies.problems().isEmpty(),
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
            details = table && table->currentItem() && table->currentItem()->text(1) == "源码支持库" &&
                      info && !info->toPlainText().contains("FNE") &&
                      info->toPlainText().contains(".eproj");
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
                      QFileInfo(source).isFile() &&
                      w.libraries->findItems("命令1", match).isEmpty() == accept,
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
    static void searches(const Str &path) {
        Workbench w;
        w.symbols.settings = EditorSettings{};
        w.open(path);
        w.show();
        flush();
        QApplication::setActiveWindow(&w);
        auto a = w.currentFile();
        auto files = w.project.editableSources();
        files.removeAll(a);
        auto b = files.value(0);
        check(!b.isEmpty() && !w.editors.contains(b), "全程序查找准备");
        auto name = Str("生成问候语");
        w.search = {name, "构建问候语", true, true, true, 1};
        check(w.findAll() == 2 && w.results[1]->count() == 2 && w.results[0]->count() == 0 &&
                  !w.editors.contains(b),
              "全字搜寻不打开无关标签页");
        w.editor()->go(4);
        w.findNext();
        auto selection = [&] {
            return w.editor()->textEdit()->textCursor().selectedText();
        };
        check(selection() == name, "从光标搜寻");
        w.findNext();
        check(w.currentFile() == b && selection() == name, "跨文件继续搜寻");
        w.findNext(true);
        check(w.currentFile() == a && selection() == name, "反向搜寻");
        w.returnToPosition();
        check(w.currentFile() == b, "跳回跨文件搜寻前位置");
        w.results[1]->itemActivated(w.results[1]->item(0));
        check(selection() == name && w.currentFile() == a, "激活搜寻结果");
        w.symbols.settings.clipboardLimit = 2;
        w.rememberCopy("甲");
        w.rememberCopy("乙");
        w.rememberCopy("丙");
        w.rememberCopy("乙");
        check(w.clips->count() == 2 && w.clips->item(0)->text() == "乙" && w.clips->item(1)->text() == "丙",
              "剪辑历史去重与容量");
        auto initial = w.editor()->source();
        w.clips->itemActivated(w.clips->item(1));
        check(w.editor()->source().contains("丙 (编辑框1.内容)"), "剪辑历史替换选区");
        w.editor()->undo();
        check(initial == w.editor()->source(), "撤销插入历史");
        check(w.findAll(true) == 2 && w.currentFile() == a, "跨页替换");
        for (auto file : {a, b}) {
            auto page = w.editors.value(file);
            check(page && page->source().contains("构建问候语"), "搜索替换写入编辑器");
            page->undo();
            check(page->source().contains(name), "每个页签一次撤销");
        }
        w.search = {".如果真结束", {}, true, false, true, 0};
        w.findNext();
        check(w.currentFile() == b && w.editor()->currentIndex() == 1 && selection() == w.search.term,
              "切换纯文本显示隐藏的结束语句");
        w.activate(a, 4);
        auto edit = w.editor()->textEdit();
        edit->setFocus();
        flush();
        QTest::keyClick(edit, Qt::Key_K, Qt::ControlModifier);
        flush();
        check(w.editor()->source().contains(".禁用 标签1.标题"), "主窗口屏蔽快捷键");
        QTest::keyClick(edit, Qt::Key_M, Qt::ControlModifier);
        flush();
        check(initial == w.editor()->source(), "主窗口解除屏蔽快捷键");
        QTest::keyClick(edit, Qt::Key_Insert);
        flush();
        check(edit->textCursor().block().text().trimmed().isEmpty(), "主窗口插入行");
        QTest::keyClick(edit, Qt::Key_F10);
        flush();
        check(initial == w.editor()->source(), "非调试状态 F10 删除行");
        w.hide();
    }
    static void shortcutProfiles(const Str &path) {
        Workbench w;
        w.symbols.settings = EditorSettings{};
        w.applyShortcuts();
        w.open(path);
        w.show();
        flush();
        auto key = [&](Qt::Key code, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
            QApplication::setActiveWindow(&w);
            auto target = w.editor() ? static_cast<QWidget *>(w.editor()->textEdit())
                                     : static_cast<QWidget *>(w.designer());
            check(target, "快捷键缺少活动页面");
            target->setFocus();
            QTest::keyClick(target, code, modifiers);
            flush();
        };
        auto bindings = [&] {
            QMap<Str, Str> names;
            for (auto action : w.menuBar()->findChildren<QAction *>()) {
                if (!action->isEnabled() || action->shortcutContext() != Qt::WindowShortcut)
                    continue;
                for (auto shortcut : action->shortcuts()) {
                    auto s = shortcut.toString(QKeySequence::PortableText);
                    if (s.isEmpty())
                        continue;
                    check(!names.contains(s),
                          "重复快捷键 " + s + " " + names.value(s) + " " + action->text());
                    names[s] = action->text();
                }
            }
            return names;
        };
        auto classic = bindings();
        check(w.symbols.settings.classicShortcuts && w.buildAction->shortcut() == QKeySequence("F7") &&
                  w.buildAction->shortcuts().contains(QKeySequence("Shift+F7")) &&
                  w.stepOverAction->shortcut() == QKeySequence("F8") &&
                  w.stopAction->shortcut() == QKeySequence("Ctrl+F5") &&
                  classic["Ctrl+F7"].contains("书签") && classic["Alt+4"].contains("组件箱") &&
                  classic["Ctrl+Shift+F"].contains("支持库"),
              "默认原版键位");
#ifdef Q_OS_MACOS
        if (!QCoreApplication::testAttribute(Qt::AA_MacDontSwapCtrlAndMeta))
            check(classic["Meta+F7"] == classic["Ctrl+F7"] && classic["Meta+F6"] == classic["Ctrl+F6"],
                  "macOS 原版同时接受物理 Control 和 Command");
#endif
        auto page = w.editor();
        auto file = w.currentFile();
        auto pos = page->source().indexOf("生成问候语");
        check(pos > 0, "测试用调用");
        page->selectRange(pos + 2, 0);
        key(Qt::Key_F1);
        check(w.hint->toPlainText().contains("生成问候语"), "F1 显示当前命令的即时帮助");
        key(Qt::Key_Q, Qt::ControlModifier);
        check(!page->textEdit()->extraSelections().isEmpty(), "Ctrl+Q 高亮待查找单词");
        key(Qt::Key_F6, Qt::ControlModifier);
        check(page->bookmarkLines() == QList<int>{4}, "Ctrl+F6 设置书签");
        w.removePage(w.docs->currentIndex());
        w.activate("源码/问候语.ecc");
        flush();
        bool jumped = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                jumped = d->objectName() == "bookmarks";
                d->accept();
            }
        });
        key(Qt::Key_F7, Qt::ControlModifier);
        check(jumped && w.currentFile() == file && w.editor()->executableLine() == 4 &&
                  w.editor()->bookmarkLines() == QList<int>{4},
              "Ctrl+F7 也能跳到已关闭页的书签");
        bool searched = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                auto filter = d->findChild<QLineEdit *>();
                searched = d->objectName() == "librarySearch" && filter;
                if (filter)
                    filter->setText("信息框");
                d->accept();
            }
        });
        key(Qt::Key_F, Qt::ControlModifier | Qt::ShiftModifier);
        check(searched && w.libraries->currentItem() &&
                  w.libraries->currentItem()->text(0).contains("信息框"),
              "Ctrl+Shift+F 在支持库中定位命令");
        key(Qt::Key_3, Qt::AltModifier);
        check(!w.leftPane->isVisible() && !w.outputPane->isVisible(), "Alt+3 同时隐藏工作夹与输出夹");
        key(Qt::Key_3, Qt::AltModifier);
        check(w.leftPane->isVisible() && w.outputPane->isVisible(), "Alt+3 同时显示工作夹与输出夹");
        key(Qt::Key_U, Qt::ControlModifier);
        auto d = w.designer();
        check(d && w.previewAction->isEnabled(), "Ctrl+U 源码返回窗口");
        auto before = d->data();
        bool preview = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto box = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                preview = box->objectName() == "windowPreview" && box->findChild<QPushButton *>("按钮1");
                box->reject();
            }
        });
        key(Qt::Key_Return, Qt::ControlModifier);
        check(preview && d->data() == before && !w.modified, "Ctrl+回车预览窗口不写回工程");
        d->select(1);
        int width = d->selected()["宽度"].toInt();
        key(Qt::Key_Right, Qt::ShiftModifier);
        check(d->selected()["宽度"] == width + 1, "Shift+方向键调整大小");
        key(Qt::Key_T, Qt::ControlModifier);
        check(d->selectedIndex() == 0 && d->selected()["名称"] == "标签1", "Ctrl+T 置顶后仍选中原组件");
        d->undo();
        d->undo();
        check(d->data() == before, "置顶和调整尺寸能分别撤销");
        key(Qt::Key_U, Qt::ControlModifier);
        check(w.editor() && w.currentFile() == file && !w.previewAction->isEnabled(),
              "Ctrl+U 窗口返回源码");

        w.symbols.settings.classicShortcuts = false;
        w.applyShortcuts();
        auto previous = bindings();
        check(previous["F7"].contains("代码") && previous["Shift+F7"].contains("设计") &&
                  w.buildAction->shortcut() == QKeySequence("F8") &&
                  w.checkAction->shortcut() == QKeySequence("Ctrl+F7") &&
                  previous["Alt+3"].contains("组件箱") && previous["Ctrl+Shift+F"].contains("整体搜寻") &&
                  w.stepOverAction->shortcut() == QKeySequence("Ctrl+F10"),
              "切回原有 IDE 键位");
        check(!previous.contains("Meta+F7"), "切换方案后没有残留的书签跳转");
        key(Qt::Key_F7, Qt::ShiftModifier);
        check(w.designer() == d, "原有 Shift+F7 查看设计");
        key(Qt::Key_F7);
        check(w.editor(), "原有 F7 查看代码");
        bool options = false;
        QTimer::singleShot(0, &w, [&] {
            if (auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                auto choice = dialog->findChild<QComboBox *>("shortcutProfile");
                options = choice && choice->count() == 2 && choice->currentIndex() == 1;
                if (choice)
                    choice->setCurrentIndex(0);
                dialog->reject();
            }
        });
        w.editorSettings();
        check(options && !w.symbols.settings.classicShortcuts &&
                  w.buildAction->shortcut() == QKeySequence("F8"),
              "取消系统配置保留键位");
        w.hide();
    }
    static void debugger(Workbench &w) {
        w.symbols.settings.classicShortcuts = true;
        w.applyShortcuts();
        auto paused = [&](int row, int depth) {
            QElapsedTimer timer;
            timer.start();
            while (!w.paused && w.stopAction->isEnabled() && timer.elapsed() < 15000)
                QTest::qWait(10);
            check(w.paused && w.editor() && w.editor()->textEdit()->textCursor().blockNumber() + 1 == row &&
                      w.calls->topLevelItemCount() == depth && w.selectedFrame == 0,
                  Str("调试器停在 %1 行，应有 %2 层调用\n").arg(row).arg(depth) + w.log->toPlainText());
        };
        auto finish = [&] {
            QElapsedTimer timer;
            timer.start();
            while (w.stopAction->isEnabled() && timer.elapsed() < 10000)
                QTest::qWait(10);
            check(!w.stopAction->isEnabled() && !w.paused && w.runAction->isEnabled() && !w.debugSocket &&
                      w.calls->topLevelItemCount() == 0 && !w.debugServer.isListening(),
                  "运行后释放调试会话");
        };
        w.open("examples/循环求和/循环求和.eproj");
        flush();
        const Str main = "源码/程序集1.ecc", other = "源码/运算.ecc";
        QApplication::setActiveWindow(&w);
        w.activate(main, 6);
        flush();
        auto page = w.editor();
        auto gutter = page->findChild<QWidget *>("lineNumbers");
        check(gutter && gutter->isVisible(), "断点栏可见");
        auto edit = page->textEdit();
        QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, {8, edit->cursorRect().center().y()});
        flush();
        check(page->breakpoints() == QSet<int>{6} && !w.modified, "点左侧设置断点");
        QTest::keyClick(edit, Qt::Key_F9);
        flush();
        check(page->breakpoints().isEmpty(), "F9 去掉断点");
        QTest::keyClick(edit, Qt::Key_F9);
        flush();
        check(page->breakpoints() == QSet<int>{6}, "F9 设置断点");
        w.addWatch("数列[3]");
        w.addWatch("合计");
        w.removePage(w.docs->currentIndex());
        w.activate(main);
        flush();
        check(w.editor()->breakpoints() == QSet<int>{6}, "重新打开源码页保留断点");
        w.runAction->trigger();
        paused(6, 1);
        check(w.currentFile() == main && w.watches->topLevelItem(0)->text(1) == "5" &&
                  w.variables->topLevelItem(0)->childCount() == 5,
              "暂停时可查看整数数组及监视项");
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ShiftModifier);
        paused(7, 2);
        check(w.currentFile() == other && w.calls->topLevelItem(0)->text(0) == "求和",
              "Shift+F8 跨文件进入子程序");
        w.calls->setCurrentItem(w.calls->topLevelItem(1));
        flush();
        check(w.currentFile() == main && w.variables->topLevelItemCount() == 1, "切换到调用方的变量和位置");
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_Period, Qt::ControlModifier);
        flush();
        check(w.currentFile() == other && w.variables->topLevelItemCount() == 3, "Ctrl+. 返回当前执行位置");
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F10);
        paused(8, 2);
        check(w.watches->topLevelItem(1)->text(1) == "0", "单步前的监视值");
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8);
        paused(9, 2);
        check(w.watches->topLevelItem(1)->text(1) == "2", "单步后刷新监视值");
        check(w.calls->topLevelItem(0)->text(3) == "8" &&
                  w.statusBar()->currentMessage().contains("第 8 行"),
              "表格视图中的调试行号不包含已隐藏的版本声明");
        w.editor()->go(8);
        QTimer::singleShot(0, &w, [&] {
            if (auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget())) {
                dialog->setTextValue("下标 ＝ 3 且 数列[下标] ＝ 5");
                dialog->accept();
            }
        });
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F9, Qt::ControlModifier);
        flush();
        check(w.editor()->breakpointConditions().contains(8), "Ctrl+F9 设置条件断点");
        w.runAction->trigger();
        paused(8, 2);
        check(w.watches->topLevelItem(1)->text(1) == "5", "跳过不符合条件的断点");
        QApplication::setActiveWindow(&w);
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F9);
        w.editor()->go(9);
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ControlModifier);
        paused(9, 2);
        check(w.watches->topLevelItem(1)->text(1) == "10" && w.editor()->breakpoints().isEmpty() &&
                  !w.runToLine && w.statusBar()->currentMessage().contains("执行到光标处"),
              "Ctrl+F8 临时运行到光标");
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F8, Qt::ControlModifier | Qt::ShiftModifier);
        paused(7, 1);
        w.runAction->trigger();
        finish();
        check(w.log->toPlainText().contains("合计为 28") && !w.modified, "运行到返回后继续执行");
        w.open("examples/源码模块/时长/时长.eproj");
        flush();
        check(w.runnable() && !w.buildsProgram() && w.runAction->isEnabled(), "易模块可以直接试跑");
        auto test = w.editor()->textEdit()->document()->find("调试输出");
        check(!test.isNull(), "模块测试语句");
        const int testLine = test.blockNumber() + 1;
        w.editor()->go(testLine);
        w.editor()->toggleBreakpoint();
        QApplication::setActiveWindow(&w);
        flush();
        QTest::keyClick(w.editor()->textEdit(), Qt::Key_F5);
        paused(testLine, 2);
        check(w.calls->topLevelItem(0)->text(0) == "_临时子程序" &&
                  w.calls->topLevelItem(1)->text(0) == "_启动子程序",
              "F5 从模块初始化进入临时子程序，支持断点和调用栈");
        w.runAction->trigger();
        finish();
        check(w.log->toPlainText().count("时长模块自测 3723") == 1 && !w.modified,
              "继续运行模块测试一次且不修改源码");
        auto resources = Project::create("自动清理", false);
        const auto entry = resources.editableSources().first();
        resources.files[entry] = R"ecc(.版本 2
.全局变量 全局资源, 记录
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 局部资源, 记录
.作用域
.自动释放 (调试输出 (“完成清理”))
#if 0
调试输出 (“跳过”)
#endif
返回 (局部资源.使用 () ＋ 全局资源.使用 ())
.作用域结束
)ecc";
        auto cleanup = Str("源码/记录.ecc");
        resources.add(
            "源码", cleanup,
            ".版本 2\n.类 记录\n.析构\n调试输出 (“析构”)\n.子程序 使用, 整数型, 公开\n返回 (0)\n");
        w.setProject(resources, {});
        flush();
        w.activate(entry, 6);
        auto start = w.editor();
        for (int row : {6, 8, 9, 10, 12}) {
            start->go(row);
            start->toggleBreakpoint();
        }
        check(start->breakpoints().isEmpty(), "作用域标记、宏指令和未启用分支不可设置断点");
        for (int row : {7, 11}) {
            start->go(row);
            start->toggleBreakpoint();
        }
        w.activate(cleanup, 4);
        w.editor()->toggleBreakpoint();
        w.runAction->trigger();
        paused(11, 1);
        check(w.currentFile() == entry, "跨文件类清理的返回值先求值");
        for (QTreeWidgetItemIterator it(w.variables); *it; ++it)
            check(!(*it)->text(0).startsWith("__ecc_返回值"), "隐藏自动清理使用的临时变量");
        w.runAction->trigger();
        paused(7, 1);
        w.runAction->trigger();
        paused(4, 2);
        check(w.currentFile() == cleanup && w.calls->topLevelItem(1)->text(0) == "_启动子程序",
              "局部析构断点保留调用方，返回行不重复触发");
        w.runAction->trigger();
        paused(4, 1);
        check(w.currentFile() == cleanup, "全局析构前调试会话仍可用");
        w.runAction->trigger();
        finish();
        check(w.log->toPlainText().contains("完成清理") && !w.log->toPlainText().contains("跳过"),
              "自动清理和预处理后的实际运行结果");
        auto p = Project::create("断点测试", false);
        p.files[p.paths("源码").first()] = R"ecc(.版本 2
.全局变量 次数, 整数型
.数据类型 信息
.成员 值, 整数型
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 资料, 信息
资料.值 ＝ 7
次数 ＝ 2
检查 (资料.值 ＝ 0)
调试输出 (标准输入 (假))
暂停 ()
返回 (0)
)ecc";
        w.setProject(p, {});
        flush();
        w.runAction->trigger();
        paused(10, 1);
        w.addWatch("资料.值");
        w.addWatch("次数");
        check(w.watches->topLevelItem(0)->text(1) == "7" && w.watches->topLevelItem(1)->text(1) == "2" &&
                  w.log->toPlainText().contains("检查条件未成立"),
              "条件断点、成员和全局变量");
        bool input = false;
        QTimer answer;
        QObject::connect(&answer, &QTimer::timeout, &w, [&] {
            auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (dialog && dialog->objectName() == "consoleInput") {
                input = dialog->textEchoMode() == QLineEdit::Password;
                dialog->setTextValue("确认输入");
                dialog->accept();
            }
        });
        answer.start(10);
        w.runAction->trigger();
        paused(12, 1);
        answer.stop();
        // Pausing on the explicit command also allows the program to be
        // stopped while it is blocked waiting for a debugger response.
        check(input && w.log->toPlainText().contains("确认输入"), "调试中的标准输入与暂停");
        w.stopAction->trigger();
        finish();
        check(w.log->toPlainText().contains("已停止"), "中止等待调试的子进程");
        // Keep all six worker calls live while inspecting the main stack,
        // then let them enter and leave functions concurrently.
        p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 EThread
.程序集 线程调试
.程序集变量 锁, 整数型
.程序集变量 就绪, 整数型
.子程序 _启动子程序, 整数型
.局部变量 门, 整数型
.局部变量 句柄, 整数型, , "6"
.局部变量 i, 整数型
.局部变量 已到, 整数型
门 ＝ 创建进入许可证 ()
锁 ＝ 创建进入许可证 ()
进入许可区 (门)
.计次循环首 (6, i)
    .如果真 (启动线程 (＆工作, 门, 句柄[i]) ＝ 假)
        返回 (1)
    .如果真结束
.计次循环尾 ()
.计次循环首 (2000, )
    进入许可区 (锁)
    已到 ＝ 就绪
    退出许可区 (锁)
    .如果真 (已到 ＝ 6)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
暂停 ()
退出许可区 (门)
.计次循环首 (6, i)
    .如果真 (等待线程 (句柄[i], 5000) ＝ 假)
        返回 (2)
    .如果真结束
    关闭线程句柄 (句柄[i])
.计次循环尾 ()
删除进入许可证 (门)
删除进入许可证 (锁)
调试输出 (“线程已退出”, 已到)
返回 (0)
.子程序 工作
.参数 门, 整数型
.局部变量 i, 整数型
进入许可区 (锁)
就绪 ＝ 就绪 ＋ 1
退出许可区 (锁)
进入许可区 (门)
退出许可区 (门)
.计次循环首 (2000, i)
    求和 (i, 1)
.计次循环尾 ()
.子程序 求和, 整数型
.参数 甲, 整数型
.参数 乙, 整数型
返回 (甲 ＋ 乙)
)ecc";
        w.setProject(p, {});
        flush();
        w.runAction->trigger();
        paused(28, 1);
        w.runAction->trigger();
        finish();
        check(w.log->toPlainText().contains("线程已退出 6") && w.log->toPlainText().contains("退出码 0"),
              "多线程回调不应改写主线程的调试栈\n" + w.log->toPlainText());
        p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 i, 整数型
.判断循环首 (真)
    i ＝ i ＋ 1
.判断循环尾 ()
)ecc";
        w.setProject(p, {});
        w.runAction->trigger();
        QElapsedTimer timer;
        timer.start();
        while (!w.pauseAction->isEnabled() && timer.elapsed() < 15000)
            QTest::qWait(10);
        check(w.pauseAction->isEnabled(), "调试会话连接 " + w.log->toPlainText());
        w.pauseAction->trigger();
        timer.restart();
        while (!w.paused && timer.elapsed() < 3000)
            QTest::qWait(10);
        check(w.paused, "发出中断请求后暂停循环");
        w.editor()->go(6);
        w.breakpointAction->trigger();
        w.runAction->trigger();
        paused(6, 1);
        w.stopAction->trigger();
        finish();
    }

public:
    static void scaledTables() {
        check(qApp->devicePixelRatio() > 1, "声明表缩放回归需要高分屏");
        signatureTable();
        horizontalNavigation();
    }
    static void cmakeProject(const Str &generator) {
        auto base = (generator.isEmpty() || generator.startsWith("Visual Studio"))
                        ? QCoreApplication::applicationDirPath()
                        : QDir::tempPath();
        BuildDirectory folder(QDir(base).filePath("e_ui_tests-XXXXXX"));
        check(folder.isValid(), "CMake 临时目录");
        auto path = folder.filePath("示例 项目/循环求和.eproj");
        auto p = Project::read("examples/循环求和/循环求和.eproj");
        p.write(path);
        Workbench w;
        w.show();
        w.open(path);
        flush();
        auto click = [&](const Str &id) {
            auto a = w.findChild<QAction *>(id);
            check(a && a->isEnabled(), "CMake 菜单动作 " + id);
            a->trigger();
            flush();
        };
        auto finish = [&](bool debug = false) {
            QElapsedTimer timer;
            timer.start();
            while (w.stopAction->isEnabled() && !w.paused && timer.elapsed() < 90000)
                QTest::qWait(10);
            auto log = w.log->toPlainText();
            check(w.paused == debug && w.cmake.task == Workbench::CMakeTask::Idle &&
                      w.stopAction->isEnabled() == debug,
                  "等待 CMake 或运行结束\n" + log);
            return log;
        };
        auto file = QFileInfo(path).absolutePath() + "/CMakeLists.txt";
        check(w.cmakeMenu->isEnabled() && !w.useCMake->isChecked() && !QFileInfo(file).exists(),
              "打开普通工程不生成 CMake 项目");
        click("cmakeCreate");
        auto text = readFile(file);
        click("cmakeCreate");
        check(w.log->toPlainText().contains("已存在") && readFile(file) == text, "保留已有 CMake 文件");
        w.cmake.generator = generator;
        click("cmakeConfigure");
        auto log = finish();
        check(w.cmake.configured && w.cmake.target == "app" && w.cmake.targets.value("app") == "program",
              "配置并识别目标\n" + log);
        bool selected = false;
        QTimer::singleShot(0, &w, [&] {
            auto d = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!d)
                return;
            auto target = d->findChild<QComboBox *>("cmakeTarget");
            selected = target && target->currentText() == "app" && target->findText("app") >= 0;
            d->accept();
        });
        click("cmakeSettings");
        check(selected, "构建设置中列出目标");
        w.activate("源码/程序集1.ecc", 6);
        w.editor()->toggleBreakpoint();
        click("useCMake");
        w.runAction->trigger();
        finish(true);
        check(w.editor()->textEdit()->textCursor().blockNumber() == 5 && w.debugSocket,
              "CMake Debug 产物命中源文件断点");
        w.runAction->trigger();
        log = finish();
        check(log.contains("合计为 28") && log.contains("退出码 0") && !log.contains("ECC_RUN=hex:") &&
                  !log.contains("ECC_LOG=hex:") && log.contains("循环求和.eproj"),
              "从 CMake 启动并继续执行，输出中显示中文路径而非编码内容\n" + log);
        w.editor()->toggleBreakpoint();
        auto c = w.editor()->textEdit()->document()->find("合计为");
        c.insertText("和是");
        click("cmakeRun");
        log = finish();
        check(log.contains("和是 28") && !w.modified, "自动保存后重新构建\n" + log);
        c = w.editor()->textEdit()->document()->find("返回 (0)");
        c.insertText("返回 (CMAKE_STATUS)");
        saveFile(file, text + "\ntarget_compile_definitions(app PRIVATE CMAKE_STATUS=0)\n");
        w.checkAction->trigger();
        log = finish();
        check(log.contains("app_ecc_check") && log.contains("退出码 0") && !log.contains("正在运行") &&
                  !w.modified,
              "勾选 CMake 后检查程序应使用目标宏且不启动程序\n" + log);

        c = w.editor()->textEdit()->document()->find("CMAKE_STATUS");
        c.insertText("未声明的测试值");
        click("cmakeCheck");
        log = finish();
        check(log.contains("CMake 检查失败") && log.contains("程序集1.ecc:") &&
                  log.contains("未声明的变量 未声明的测试值") && !log.contains("正在运行"),
              "构建失败时保留中文位置和诊断\n" + log);
        c = w.editor()->textEdit()->document()->find("未声明的测试值");
        c.insertText("CMAKE_STATUS");

        saveFile(file, text + R"cmake(
easy_add_executable(other PROJECT "循环求和.eproj")
target_compile_definitions(other PRIVATE CMAKE_STATUS=0)
)cmake");
        QTimer choose;
        bool offered = false;
        QObject::connect(&choose, &QTimer::timeout, &w, [&] {
            auto dialog = qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "cmakeSelectTarget")
                return;
            auto names = dialog->comboBoxItems();
            offered = names.contains("app") && names.contains("other");
            dialog->setTextValue("other");
            dialog->accept();
        });
        choose.start(10);
        click("cmakeCheck");
        log = finish();
        choose.stop();
        check(offered && w.cmake.target == "other" && w.cmake.explicitTarget &&
                  log.contains("other_ecc_check") && log.contains("退出码 0"),
              "同一工程的多个目标应由用户选择\n" + log);

        auto elsewhere = QFileInfo(path).absolutePath() + "/其他/其他.eproj";
        p.write(elsewhere);
        saveFile(file, text + "\neasy_add_executable(other PROJECT \"其他/其他.eproj\")\n");
        click("cmakeRun");
        log = finish();
        check(!log.contains("正在运行") && !w.debugSocket && log.contains("属于其他工程"),
              "同名目标改指其他工程后不得沿用旧选择运行\n" + log);
        auto settings = [&](const Str &source, const Str &name) {
            bool changed = false;
            QTimer::singleShot(0, &w, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto root = dialog->findChild<QLineEdit *>("cmakeSource");
                auto target = dialog->findChild<QComboBox *>("cmakeTarget");
                if (root && target) {
                    if (!source.isEmpty())
                        root->setText(source);
                    if (!name.isEmpty())
                        target->setCurrentText(name);
                    changed = true;
                }
                dialog->accept();
            });
            click("cmakeSettings");
            check(changed, "修改 CMake 源码目录或目标");
        };
        auto foreign = p.writeCMake(elsewhere);
        saveFile(foreign,
                 readFile(foreign) +
                     "\nadd_custom_target(prepare COMMAND \"${CMAKE_COMMAND}\" -E echo CUSTOM_READY)\n");
        settings(QFileInfo(elsewhere).absolutePath(), {});
        click("cmakeBuild");
        log = finish();
        check(w.cmake.target.isEmpty() && !log.contains("正在构建") && !w.cmake.explicitTarget,
              "更换源码目录后无匹配项不得默认构建所有目标\n" + log);
        settings({}, "prepare");
        click("cmakeBuild");
        log = finish();
        check(log.contains("CUSTOM_READY") && log.contains("退出码 0"), "显式指定自定义目标可构建\n" + log);
        click("cmakeCheck");
        log = finish();
        check(!log.contains("CUSTOM_READY") && !log.contains("正在检查"), "检查不能执行任意自定义目标");
        settings(QFileInfo(path).absolutePath(), {});
        saveFile(file, text);
        c = w.editor()->textEdit()->document()->find("返回 (CMAKE_STATUS)");
        c.insertText("返回 (错误的变量)");
        click("cmakeRun");
        log = finish();
        check(log.contains("失败") && !log.contains("正在运行") && !w.debugSocket,
              "构建失败不得运行旧产物\n" + log);
        w.closeProject();
        check(!w.cmakeMenu->isEnabled() && w.cmake.targets.isEmpty() && !w.useCMake->isChecked(),
              "关闭工程重置 CMake 会话");
        w.open(path);
        check(w.process.state() == QProcess::NotRunning && w.cmake.targets.isEmpty() &&
                  w.cmake.entries.isEmpty() && w.cmake.target.isEmpty() && !w.cmake.explicitTarget,
              "重开工程不执行 CMake 脚本，也不继承目标");
        auto mod = Project::createModule("校验");
        mod.files[mod.paths("源码").first()] = R"ecc(.版本 2
.程序集 工具
.子程序 _启动子程序, 整数型
_临时子程序 ()
返回 (0)
.子程序 _临时子程序
调试输出 (“ModuleTest”, 数据 ())
.子程序 数据, 整数型, 公开
返回 (MODULE_STATUS)
)ecc";
        auto module = folder.filePath("模块/校验.eproj");
        mod.write(module);
        auto script = mod.writeCMake(module);
        saveFile(script,
                 readFile(script) +
                     "\nset_property(TARGET module APPEND PROPERTY COMPILE_DEFINITIONS MODULE_STATUS=5)\n");
        w.open(module);
        w.cmake.generator = generator;
        click("cmakeCheck");
        log = finish();
        check(log.contains("退出码 0") && !QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec") &&
                  log.contains("module_ecc_check") && !log.contains("正在运行"),
              "易模块检查应校验对应配置且不写入构建产物\n" + log);
        click("cmakeRun");
        log = finish();
        check(log.count("ModuleTest 5") == 1 && log.contains("退出码 0") &&
                  !QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec"),
              "CMake 单独运行易模块按目标展开宏，不发布 .ec\n" + log);
        click("cmakeBuild");
        log = finish();
        check(log.contains("退出码 0") && QFileInfo::exists(w.cmake.build + "/modules/Debug/校验.ec") &&
                  !readFile(w.cmake.build + "/modules/Debug/校验.ec").contains("ModuleTest"),
              "构建易模块应生成对应配置的 .ec\n" + log);

        auto lib = Project::createSupport("算法");
        lib.files[lib.paths("源码").first()].replace("返回 (0)", "返回 (SUPPORT_STATUS)");
        auto source = folder.filePath("源码 支持库/算法.eproj");
        lib.write(source);
        w.open(source);
        click("cmakeCreate");
        script = QFileInfo(source).absolutePath() + "/CMakeLists.txt";
        check(readFile(script).contains("easy_add_support_library(support PROJECT") &&
                  !w.findChild<QAction *>("cmakeRun")->isEnabled(),
              "支持库生成 CMake 静态库目标，禁用运行");
        saveFile(script,
                 readFile(script) + "\ntarget_compile_definitions(support PRIVATE SUPPORT_STATUS=31)\n");
        w.cmake.generator = generator;
        click("useCMake");
        w.checkAction->trigger();
        log = finish();
        check(w.cmake.target == "support" && w.cmake.targets.value("support") == "support" &&
                  log.contains("support_ecc_check") && log.contains("退出码 0") &&
                  !log.contains("正在运行"),
              "支持库目标检查读取 CMake 编译选项\n" + log);
        w.buildAction->trigger();
        log = finish();
        QDirIterator archives(w.cmake.build, {"*算法.a", "*算法.lib"}, QDir::Files,
                              QDirIterator::Subdirectories);
        check(log.contains("退出码 0") && !log.contains("正在运行") && archives.hasNext() &&
                  QFileInfo(archives.next()).size() > 0,
              "支持库 CMake 构建生成静态库\n" + log);
        const auto group = folder.filePath("组件组");
        auto duration = Project::read("examples/源码模块/时长/时长.eproj");
        auto child = group + "/时长/时长.eproj";
        duration.write(child);
        saveFile(group + "/时长/CMakeLists.txt", readFile("examples/源码模块/时长/CMakeLists.txt"));
        saveFile(group + "/CMakeLists.txt", R"cm(cmake_minimum_required(VERSION 3.20)
project(Parent LANGUAGES CXX)
find_package(EasyLanguage CONFIG REQUIRED)
add_subdirectory("时长")
easy_add_executable(example PROJECT "使用/示例.eproj" MODULES duration)
)cm");
        auto client = Project::read("examples/源码模块/示例.eproj");
        client.index["模块"] = List{"../时长/时长.eproj"};
        auto nested = group + "/使用/示例.eproj";
        client.write(nested);
        w.open(child);
        w.cmake.generator = generator;
        check(QFileInfo(w.cmake.source) == QFileInfo(group) && !w.cmake.configured,
              "按字面 add_subdirectory 找到源码模块根目录，打开时不运行 CMake");
        click("cmakeCheck");
        log = finish();
        check(w.cmake.target == "duration" && w.cmake.targets.value("duration") == "source_module" &&
                  log.contains("duration_ecc_check") && log.contains("退出码 0"),
              "源码模块目标可以单独检查\n" + log);
        click("cmakeBuild");
        log = finish();
        check(log.contains("退出码 0") && !QFileInfo::exists(w.cmake.build + "/modules"),
              "源码模块单独构建无需 .ec\n" + log);
        click("cmakeRun");
        log = finish();
        check(log.count("时长模块自测 3723") == 1 && log.contains("退出码 0"),
              "CMake 可以直接运行子目录的源码模块\n" + log);
        w.open(nested);
        w.cmake.generator = generator;
        check(QFileInfo(w.cmake.source) == QFileInfo(group), "应用子目录使用声明该目标的 CMakeLists.txt");
        click("cmakeRun");
        log = finish();
        check(w.cmake.target == "example" && log.contains("3723 秒") && !log.contains("时长模块自测") &&
                  log.contains("退出码 0"),
              "从主工程运行带子目录源码模块的程序\n" + log);
        w.close();
    }
    static void cmakeWindows(const Str &path, const Str &target) {
        Workbench w;
        BuildDirectory folder(QCoreApplication::applicationDirPath() + "/cross-XXXXXX");
        check(folder.isValid(), "创建交叉编译目录");
        w.show();
        w.open(path, false);
        flush();
        const auto expected = MacroTarget::parse(target);
        const auto key = expected.name() == MacroTarget::host().name() ? Str("host") : target;
        auto action = w.findChild<QAction *>("buildTarget-" + key);
        check(action, "找不到编译目标 " + target);
        action->trigger();
        check(w.buildTarget.name() == expected.name(), "未切换到 " + expected.name());
        w.cmake.build = folder.path();
        w.cmake.config = "Release";
        const auto run = w.buildTarget.runnableHere();
        w.findChild<QAction *>(run ? "cmakeRun" : "cmakeBuild")->trigger();
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 180000)
            QTest::qWait(30);
        auto log = w.log->toPlainText();
        std::printf("%s\n", log.right(900).toUtf8().constData());
        check(w.cmake.task == Workbench::CMakeTask::Idle && !w.stopAction->isEnabled() &&
                  w.cmake.targets.value(w.cmake.target) == "program" && log.contains("退出码 0") &&
                  !w.modified && (!run || log.contains("正在运行")),
              "IDE 的 " + target + " CMake 构建未完成\n" + log.right(1600));
        QDirIterator files(folder.path(), {"*.exe"}, QDir::Files, QDirIterator::Subdirectories);
        while (files.hasNext()) {
            const auto name = files.next();
            if (name.contains("/CMakeFiles/"))
                continue;
            const auto pe = readFile(name);
            if (pe.size() < 64 || !pe.startsWith("MZ"))
                continue;
            auto offset = qFromLittleEndian<quint32>(pe.constData() + 60);
            if (offset > quint32(pe.size() - 26) || pe.mid(int(offset), 4) != Bytes("PE\0\0", 4))
                continue;
            auto machine = qFromLittleEndian<quint16>(pe.constData() + offset + 4);
            auto magic = qFromLittleEndian<quint16>(pe.constData() + offset + 24);
            if (expected.bits() == 32 ? (machine == 0x14c && magic == 0x10b)
                                      : (machine == 0x8664 && magic == 0x20b))
                return;
        }
        fail("CMake 没有生成 " + expected.name() + " 程序");
    }
    static void buildModule(const Str &path) {
        QTemporaryDir temp;
        check(temp.isValid(), "创建模块导出目录");
        const auto file = temp.filePath("生成.ec");
        Workbench w;
        w.show();
        flush();
        check(w.open(path, false) && w.runnable() && !w.buildsProgram() &&
                  originalFormat(w.project) == LegacyFormat::Program,
              "未识别 .e 模块源码");
        if (auto target = w.findChild<QAction *>("buildTarget-win32"))
            check(target->isChecked(), "原版模块默认 Windows x86");
        check(w.buildTarget.name() == "Windows-x86" &&
                  w.runAction->isEnabled() == w.buildTarget.runnableHere() && w.buildAction->isEnabled() &&
                  !w.findChild<QAction *>("recoverModule")->isEnabled(),
              "模块源码在可用的 Windows x86 目标上允许直接运行，保留 F7 编译");
        QApplication::setActiveWindow(&w);
        flush();
        w.checkAction->trigger();
        check(w.log->toPlainText().contains(".ec 生成和回读校验通过") && !w.modified &&
                  !QFileInfo::exists(file),
              "Win32 模块检查使用 F7 的原格式分支\n" + w.log->toPlainText().right(300));
        // The offscreen plugin has no window manager to reactivate the
        // editor when the progress dialog closes.
        flush();
        QApplication::setActiveWindow(&w);
        flush();
        bool picked = false;
        QTimer choose;
        QObject::connect(&choose, &QTimer::timeout, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            auto picker = qobject_cast<QFileDialog *>(dialog);
            if (!picker)
                return;
            choose.stop();
            picked =
                picker->selectedNameFilter().contains("*.ec)") && picker->windowTitle().contains("x86");
            picker->setDirectory(temp.path());
            picker->selectFile(file);
            if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                edit->setText(file);
            dialog->accept();
        });
        choose.start(25);
        QTest::keyClick(&w, Qt::Key_F7);
        choose.stop();
        check(picked && QFileInfo::exists(file) && !w.modified,
              "Win32 模块源码 F7 生成 .ec\n" + w.log->toPlainText().right(300));
        Stats stats;
        const auto exported = e::open(file, &stats);
        check(originalFormat(exported) == LegacyFormat::Module && stats.methods > 0 &&
                  encodeLegacy(exported, {}) == readFile(file),
              "编译得到的 .ec 可以再次解析及逐字节回写");
        std::printf("F7 Windows-x86: %lld bytes, %s\n", static_cast<long long>(QFileInfo(file).size()),
                    stats.summary().toUtf8().constData());
    }
    static void runProject(const Str &platform, const Str &path, const Str &module = {}) {
        Workbench w;
        w.show();
        flush();
        QSet<Str> stages;
        QTimer sample;
        QObject::connect(&sample, &QTimer::timeout, &w, [&] {
            auto dialog = QApplication::activeModalWidget();
            if (!dialog || dialog->objectName() != "projectProgress")
                return;
            if (auto label = dialog->findChild<QLabel *>())
                stages.insert(label->text());
        });
        sample.start(50);
        const auto target = MacroTarget::parse(platform);
        const auto key = target.name() == MacroTarget::host().name() ? Str("host") : platform;
        auto action = w.findChild<QAction *>("buildTarget-" + key);
        check(action, "没有编译目标 " + platform);
        if (module.isEmpty()) {
            check(w.open(path, false), "未打开工程");
        } else {
            auto p = e::open(path);
            Dependencies::addModule(p, module, true);
            w.setProject(std::move(p), path);
        }
        action->trigger();
        flush();
        check(w.buildTarget.name() == target.name(), "编译目标未切换");
        check(w.dependencies.problems().isEmpty(), w.dependencies.problems().join("\n"));
        QApplication::setActiveWindow(&w);
        flush();
        QTest::keyClick(&w, Qt::Key_F5);
        sample.stop();
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 120000)
            QTest::qWait(25);
        auto log = w.log->toPlainText();
        std::printf("progress=%d\n%s\n", int(stages.size()), log.right(600).toUtf8().constData());
        check(!w.stopAction->isEnabled() && log.contains("退出码 0") && !w.modified,
              "F5 执行失败 " + log.right(600));
    }
    static void installedKit(const Str &path) {
        Workbench w;
        w.show();
        flush();
        check(!w.projectOpen && !w.docs->count(), "安装版启动时应为空白工作区");
#ifdef Q_OS_WIN
        check(QCoreApplication::testAttribute(Qt::AA_EnableHighDpiScaling) &&
                  QGuiApplication::highDpiScaleFactorRoundingPolicy() ==
                      Qt::HighDpiScaleFactorRoundingPolicy::PassThrough &&
                  w.size().boundedTo(w.screen()->availableSize()) == w.size(),
              "安装版应按系统缩放，初始窗口应在工作区内");
#endif
        w.open(path, false);
        w.runArguments =
            QStringList{"--ecc-test", "--set=编辑框1.内容=小易", "--click=按钮1", "--read=标签1.标题"};
        QApplication::setActiveWindow(&w);
        flush();
        QTest::keyClick(&w, Qt::Key_F5);
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 45000)
            QTest::qWait(15);
        const auto log = w.log->toPlainText();
        check(log.contains("你好，小易！") && log.contains("退出码 0") && !w.modified,
              "安装版 F5 未能运行窗口事件\n" + log);
#ifdef Q_OS_WIN
        if (QFileInfo::exists(QCoreApplication::applicationDirPath() + "/targets/Windows-x86/ert.lib")) {
            const auto original = w.cmake.build;
            w.findChild<QAction *>("buildTarget-win32")->trigger();
            flush();
            check(w.buildTarget.cpu == "x86" && w.cmake.build != original, "编译目标切换应隔离 CMake 缓存");
            QTest::keyClick(&w, Qt::Key_F5);
            timer.restart();
            while (w.stopAction->isEnabled() && timer.elapsed() < 45000)
                QTest::qWait(15);
            const auto report = w.log->toPlainText();
            check(report.contains("Windows-x86") && report.contains("你好，小易！") &&
                      report.contains("退出码 0"),
                  "交叉编译后在 Windows 上执行 x86 窗口事件\n" + report);
            w.findChild<QAction *>("buildTarget-host")->trigger();
            check(w.cmake.build == original && !w.modified, "切回本机应恢复原构建目录，工程没有变动");
        }
#endif
    }
    static void openOnly(const Str &path, bool prompt) {
        // Exercise the same editor and designer as a user opening an external
        // sample. Do not save, build or execute anything from the project.
        Workbench w;
        bool continued = false;
        QTimer promptTimer;
        QObject::connect(&promptTimer, &QTimer::timeout, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog || dialog->objectName() != "dependencies")
                return;
            promptTimer.stop();
            auto tree = dialog->findChild<QTreeWidget *>("references");
            auto ok = dialog->findChild<QPushButton *>("acceptDependencies");
            auto locate = dialog->findChild<QPushButton *>("locate");
            continued = tree && tree->currentItem() && ok && ok->text() == "继续编辑" && locate &&
                        locate->isEnabled();
            if (continued)
                ok->click();
            else
                dialog->reject();
        });
        if (prompt)
            promptTimer.start(20);
        w.open(path, prompt);
        promptTimer.stop();
        w.show();
        flush();
        if (prompt)
            check(continued && !w.dependencies.problems().isEmpty(),
                  "缺失依赖时显示定位对话框并允许继续编辑");
        check(!w.modified && w.docs->count() > 0, "载入后应有打开的文档");
        auto files = w.project.editableSources();
        if (!files.isEmpty())
            check(w.editor() != nullptr, "程序应在编辑器中打开");
        auto entry = w.currentFile();
        int dragged = 0, expanded = 0, restored = 0;
        for (auto &file : files) {
            w.activate(file);
            flush();
            check(w.editor() && w.currentFile() == file, "切换源码页失败");
            auto edit = w.editor()->textEdit();
            auto horizontal = edit->horizontalScrollBar();
            check(horizontal->value() == horizontal->minimum(),
                  Str("切换到 %1 后首列被裁切，横向偏移 %2").arg(file).arg(horizontal->value()));
            auto bar = edit->verticalScrollBar();
            auto doc = edit->document();
            auto clickExpand = [&](const QTextBlock &b) {
                bar->setValue(b.firstLineNumber());
                flush();
                auto gutter = w.editor()->findChild<QWidget *>("lineNumbers");
                auto point = QPoint(gutter->width() - 16, edit->cursorRect(QTextCursor(b)).center().y());
                check(
                    gutter->rect().contains(point),
                    Str("子程序展开标记不在可视区域内 %1:%2，纵坐标 %3，视口高度 %4，起始行 %5，滚动位置 %6 / %7，页长 %8，可见行 %9")
                        .arg(file)
                        .arg(b.blockNumber() + 1)
                        .arg(point.y())
                        .arg(gutter->height())
                        .arg(b.firstLineNumber())
                        .arg(bar->value())
                        .arg(bar->maximum())
                        .arg(bar->pageStep())
                        .arg(doc->lineCount()));
                const int before = doc->lineCount();
                QTest::mouseClick(gutter, Qt::LeftButton, Qt::NoModifier, point);
                flush();
                auto data = BlockView::get(b);
                check((!data || !data->folded) && doc->lineCount() >= before &&
                          bar->maximum() + bar->pageStep() == doc->lineCount(),
                      Str("展开后滚动范围应覆盖全部可见行 %1:%2，最大值 %3，页长 %4，可见行 %5")
                          .arg(file)
                          .arg(b.blockNumber() + 1)
                          .arg(bar->maximum())
                          .arg(bar->pageStep())
                          .arg(doc->lineCount()));
            };
            // Open each saved procedure directly, before a command like
            // Unfold All or a cursor jump can reset the actual imported state.
            for (auto b = doc->firstBlock(); b.isValid(); b = b.next()) {
                auto data = BlockView::get(b);
                if (b.isVisible() && data && data->folded && b.text().trimmed().startsWith(".子程序 ")) {
                    clickExpand(b);
                    ++restored;
                }
            }
            w.editor()->unfoldAll();
            flush();
            if (bar->maximum() > 0) {
                const int full = bar->maximum();
                // Repeat the user's workflow on the last substantial
                // procedure. Scrolling must work before a cursor jump or resize.
                const int visible = doc->lineCount();
                int lines = 0;
                for (auto b = doc->lastBlock(); b.isValid(); b = b.previous()) {
                    if (!b.isVisible())
                        continue;
                    if (!b.text().trimmed().startsWith(".子程序 ")) {
                        ++lines;
                        continue;
                    }
                    if (lines < 2) {
                        lines = 0;
                        continue;
                    }
                    w.editor()->restoreFolds({{b.blockNumber() + 1, 0}});
                    flush();
                    if (doc->lineCount() < visible) {
                        clickExpand(b);
                        check(doc->lineCount() == visible && bar->maximum() == full,
                              "点击子程序展开标记恢复整页滚动范围 " + file);
                        ++expanded;
                    }
                    break;
                }
                if (bar->value() == bar->maximum()) {
                    bar->setValue(bar->minimum());
                    flush();
                }
                dragToEnd(bar);
                ++dragged;
            }
            auto last = doc->lastBlock();
            while (last.isValid() && !last.isVisible())
                last = last.previous();
            if (last.isValid()) {
                auto box = edit->cursorRect(QTextCursor(last));
                check(box.top() >= 0 && box.bottom() < edit->viewport()->height(),
                      Str("全部展开后最后一行不可见 %1  行 %2  滚动上限 %3  位置 %4  视口高度 %5")
                          .arg(file)
                          .arg(last.blockNumber() + 1)
                          .arg(bar->maximum())
                          .arg(box.bottom())
                          .arg(edit->viewport()->height()));
            }
            edit->moveCursor(QTextCursor::End);
            edit->ensureCursorVisible();
            flush();
            check(!w.modified, "浏览源码不应产生修改");
        }
        if (!entry.isEmpty())
            w.activate(entry);
        w.sync();
        check(!w.modified, "打开原程序不应产生修改");
        if (path.endsWith(".e", Qt::CaseInsensitive) || path.endsWith(".ec", Qt::CaseInsensitive))
            check(encodeLegacy(w.project, {}) == readFile(path), "编辑器同步后原文件数据应一致");
        auto methods = [&](const Str &file) {
            int count = 0;
            for (auto &s : w.symbols.fileSymbols(file))
                if (s.category == "子程序")
                    ++count;
            return count;
        };
        int local = 0, cached = 0;
        for (auto &file : files)
            local += methods(file);
        for (auto &d : w.dependencies.items)
            if (d.kind == DependencyKind::Module && d.missing() && d.owner.isEmpty())
                cached += methods("#" + QFileInfo(d.requested).fileName());
        std::printf("IDE 打开成功，%d 个源码文件，%d 个窗口，%d 项未解析依赖，文档未修改\n"
                    "本地子程序 %d，当前页子程序 %d，保存的模块子程序签名 %d\n"
                    "按原文件展开 %d 个子程序，重新收放 %d 页，拖动滚动条到底 %d 页\n",
                    files.size(), w.project.paths("窗口").size(), w.dependencies.problems().size(), local,
                    methods(w.currentFile()), cached, restored, expanded, dragged);
    }
    static void longTextConstants() {
        const Str before = "第一行\r\n“引号”和逗号, " + Str("字").repeated(4000) + "\r\n";
        auto p = Project::create("常量测试", false);
        const Str file = "源码/常量资源.ecc";
        const Str source = ".版本 2\n.长文本 欢迎, " + quote(before) +
                           ", 公开, 备注\n"
                           ".常量 普通常量, 16\n.长文本 短, “短”\n";
        p.add("源码", file, source.toUtf8());
        auto original = encodeLegacy(p, {});
        auto ref = decodeLegacy(original, {});
        auto constants = ref.index["原格式"].toObject()["常量资源"].toArray();
        check(constants.at(0).toObject()["标志"].toInt() == 18 &&
                  constants.at(2).toObject()["标志"].toInt() == 16 && ref.files[file] == source.toUtf8() &&
                  encodeLegacy(ref, {}) == original,
              "长文本编辑位与公开位应独立保留");
        Workbench w;
        w.setProject(p, {});
        w.show();
        w.activate(file, 2);
        flush();
        auto editor = w.editor();
        auto edit = editor->textEdit();
        auto valueCell = [&](int line) {
            editor->go(line);
            QTest::keyClick(edit, Qt::Key_Tab);
            flush();
            return edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().center() -
                   edit->viewport()->pos();
        };
        auto pos = valueCell(2);
        check(edit->horizontalScrollBar()->maximum() < 500 && pos.x() < 300, "长文本不应撑宽常量表");
        bool opened = false;
        auto dialog = [&](bool confirm) {
            opened = false;
            QTimer::singleShot(0, &w, [&, confirm] {
                auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dlg)
                    return;
                auto text = dlg->findChild<QPlainTextEdit *>("constantValue");
                auto name = dlg->findChild<QLineEdit *>("constantName");
                opened = text && name && name->isReadOnly() && name->text() == "欢迎" &&
                         text->toPlainText() == Str(before).replace("\r\n", "\n");
                if (text)
                    text->setPlainText("  甲,乙\n“丙”\n");
                if (confirm)
                    dlg->accept();
                else
                    dlg->reject();
            });
        };
        dialog(false);
        QTest::mouseDClick(edit->viewport(), Qt::LeftButton, {}, pos);
        flush();
        check(opened && !w.modified && editor->source() == source, "双击查看或取消不改动常量");
        QTest::keyClick(edit, Qt::Key_A);
        QTest::keyClick(edit, Qt::Key_Delete);
        check(editor->source() == source, "不能直接改写折叠的值");
        dialog(true);
        QTest::keyClick(edit, Qt::Key_Return);
        flush();
        auto after = Str(source).replace(quote(before), quote("  甲,乙\r\n“丙”\r\n"));
        check(opened && editor->source() == after && w.modified, "回车编辑只应替换常量值，保留换行及备注");
        editor->undo();
        flush();
        check(editor->source() == source, "撤销长文本编辑");
        editor->redo();
        flush();
        check(editor->source() == after, "重做长文本编辑");
        editor->showSource(true);
        check(edit->toPlainText() == after, "源码视图保留转义文本");
        editor->showSource(false);
        valueCell(3);
        QTest::keyClick(edit, Qt::Key_2);
        check(editor->source().contains(".常量 普通常量, 162"), "普通数值常量仍可直接编辑");
        QTimer::singleShot(0, &w, [&] {
            auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dlg)
                return;
            if (auto name = dlg->findChild<QLineEdit *>("constantName"))
                name->setText("新文本");
            if (auto text = dlg->findChild<QPlainTextEdit *>("constantValue"))
                text->setPlainText("一\n二");
            dlg->accept();
        });
        w.findChild<QAction *>("newLongText")->trigger();
        flush();
        check(editor->source().contains(".长文本 新文本, " + quote("一\r\n二")),
              "通过插入菜单新建长文本常量");
        w.sync();
        auto result = decodeLegacy(encodeLegacy(w.project, {}), {});
        check(result.files[file].contains(quote("  甲,乙\r\n“丙”\r\n").toUtf8()) &&
                  result.files[file].contains(".长文本 新文本"),
              "改动后的长文本按原风格保存");
    }
    static void originalFolds() {
        auto p = Project::create("收缩测试", false);
        p.files[p.editableSources().first()] =
            ".版本 2\n.程序集 程序集1\n.子程序 _启动子程序, 整数型\n.局部变量 数, 整数型\n"
            "' *** 缩略程序块 ***\n.如果真 (真)\n.禁用   ' 内层\n数 ＝ 1\n.如果真结束\n返回 (数)\n"
            ".子程序 另一段, , 公开\n返回 ()\n";
        p = decodeLegacy(encodeLegacy(p, libraryPath()), libraryPath());
        auto file = p.editableSources().first();
        auto original = p.index["原格式"].toObject();
        auto units = original["程序集"].toArray();
        auto unit = units.at(0).toObject();
        auto methods = unit["子程序"].toArray();
        auto first = methods.at(0).toObject();
        QStringList text;
        const auto source = Source::parse(p);
        for (const auto &line : source.units.first().methods.first().body)
            text.append(line.text + "\t" + line.comment);
        first["源码核对"] = Str::fromLatin1(
            QCryptographicHash::hash(text.join('\n').toUtf8(), QCryptographicHash::Sha256).toHex());
        first["标志"] = 48;
        first["行属性"] = List{List{0, 8, 0, 4}, List{2, 8, 0, 1}};
        methods[0] = first;
        unit["子程序"] = methods;
        units[0] = unit;
        original["程序集"] = units;
        p.index["原格式"] = original;
        auto bytes = encodeLegacy(p, libraryPath());
        auto decoded = decodeLegacy(bytes, libraryPath());
        check(encodeLegacy(decoded, libraryPath()) == bytes &&
                  legacyFolds(decoded, file) == QMap<int, int>{{3, 0}, {5, 9}, {7, 8}},
              "子程序和嵌套缩略程序块原格式范围");
        Workbench w;
        w.setProject(decoded, {});
        auto page = w.editor();
        check(page && w.currentFile() == file, "已打开折叠文件");
        auto doc = page->textEdit()->document();
        auto visible = [&](int n) {
            return doc->findBlockByNumber(n - 1).isVisible();
        };
        check(visible(3) && !visible(4) && !visible(10) && visible(11) && visible(12),
              "原版收缩不遮盖下个子程序");
        page->go(3);
        page->toggleFold();
        page->refreshColors();
        check(visible(4) && visible(5) && !visible(6) && !visible(8) && visible(10),
              "重绘保留收缩的程序块");
        page->go(5);
        page->toggleFold();
        check(visible(6) && visible(7) && !visible(8), "展开外层仍保留内层收缩");
        page->showSource(true);
        check(visible(8) && visible(9), "文本模式显示全部折叠内容");
        page->showSource(false);
        page->go(5);
        page->toggleFold();
        check(!visible(6) && !visible(8), "切回表格仍可收缩");
        page->go(8);
        check(visible(6) && visible(8) && page->textEdit()->textCursor().blockNumber() == 7 &&
                  !w.modified && !doc->isUndoAvailable() &&
                  page->source().toUtf8() == decoded.files.value(file),
              "跳转展开所有包含目标的缩略范围，不改正文");
        auto edited = decoded;
        edited.files[file].replace("＝ 1", "＝ 2");
        check(legacyFolds(edited, file) == QMap<int, int>{{3, 0}}, "编辑后不再套用过期的程序块长度");
        edited.files[file].replace("_启动子程序", "另一个子程序");
        check(legacyFolds(edited, file).isEmpty(), "改名后不把收缩状态应用到同一位置的其他方法");
    }
    static void delayedImageRelease() {
#ifdef Q_OS_WIN
        QTemporaryDir parent;
        check(parent.isValid(), "建立临时编译根目录");
        std::unique_ptr<BuildDirectory, Workbench::RemoveBuild> build(
            new BuildDirectory(parent.filePath("build-XXXXXX")));
        check(build->isValid(), "建立占用测试目录");
        auto path = build->path();
        FILE *handle = nullptr;
        auto file = build->filePath("program.exe").toStdWString();
        check(_wfopen_s(&handle, file.c_str(), L"wb") == 0, "模拟 Windows 暂时占用生成的程序");
        std::unique_ptr<FILE, decltype(&std::fclose)> lock(handle, &std::fclose);
        build.reset();
        QTest::qWait(1500);
        check(QFileInfo::exists(path), "程序占用期间保留目录");
        lock.reset();
        check(QTest::qWaitFor([&] { return !QFileInfo::exists(path); }, 4000),
              "程序解除占用后自动清理目录");
#endif
    }
    static void run() {
        delayedImageRelease();
        longTextConstants();
        builtinNavigation();
        originalFolds();
        extensionPreview();
        QTemporaryDir temp;
        check(temp.isValid(), "创建临时工程");
        auto path = temp.filePath("问候.eproj");
        Project::read("examples/窗口问候/窗口问候.eproj").write(path);
        Designer pages({{"名称", "窗口"}, {"宽度", 460}, {"高度", 340}});
        pages.resize(600, 420);
        pages.show();
        flush();
        pages.add("选择夹", {40, 40, 260, 204});
        pages.add("按钮", {60, 72, 80, 30});
        check(pages.selected()["父组件"] == "选择夹1" && pages.selected()["左边"] == 20 &&
                  pages.selected()["顶边"] == 32 && pages.selected()["所属子夹"] == 0,
              "按相对坐标创建子组件");
        pages.select(0);
        pages.setPropertyValue("现行子夹", 1);
        pages.add("编辑框", {60, 72, 80, 30});
        check(pages.selected()["所属子夹"] == 1, "添加组件到第二页");
        auto clickPage = [&](QPoint pos) {
            QTest::mouseClick(pages.viewport(), Qt::LeftButton, Qt::NoModifier, pos);
            flush();
        };
        clickPage({95, 121});
        check(pages.selected()["类型"] == "编辑框", "第二页命中编辑框");
        clickPage({70, 89});
        check(pages.selected()["现行子夹"] == 0, "单击选择夹切页");
        clickPage({95, 121});
        check(pages.selected()["类型"] == "按钮", "切页后命中重叠的按钮");
        pages.select(0);
        pages.setPropertyValue("名称", "容器");
        check(pages.data()["组件"].toArray().at(2).toObject()["父组件"] == "容器", "更改父组件名称");
        pages.removeSelected();
        check(pages.data()["组件"].toArray().isEmpty(), "删除容器同时移除子组件");
        pages.undo();
        check(pages.data()["组件"].toArray().size() == 3, "还原组件层级");
        auto sample = Project::create("嵌套", true);
        auto layout = pages.data();
        layout["程序集"] = "窗口程序集1";
        layout["名称"] = "_启动窗口";
        auto formPath = sample.paths("窗口").first();
        sample.files[formPath] = dump(layout);
        sample.files[sample.paths("源码").first()] = ".版本 2\n.程序集 窗口程序集1\n";
        auto nested = encodeLegacy(sample, libraryPath());
        auto decoded = decodeLegacy(nested, libraryPath());
        auto children = json(decoded.files[decoded.paths("窗口").first()])["组件"].toArray();
        Hierarchy tree(children);
        check(tree.valid && tree.nodes.size() == 3 && tree.nodes[1].parent == 0 &&
                  tree.nodes[2].parent == 0 && tree.nodes[2].page == 1 && tree.nodes[1].active &&
                  !tree.nodes[2].active && encodeLegacy(decoded, libraryPath()) == nested,
              "页号、父子关系和旧格式往返");
        pages.close();
        shortcutProfiles(path);
        projectLifecycle(path, temp.path());
        unitNavigation();
        mouseNavigation(path);
        rangeProperties();
        dataSourceProperties();
        sourceModuleNavigation();
        {
            QTemporaryDir temp;
            const auto input = temp.filePath("易模块源码.e");
            saveFile(input, encodeLegacy(Project::createModule("测试模块"), {}, LegacyFormat::Program));
            buildModule(input);
        }
        libraryNavigation();
        supportProject();
        searches(path);
        Workbench w;
        w.resize(980, 640); // The drag selection below needs both ends of the statement visible.
        w.symbols.settings = EditorSettings{};
        auto app = static_cast<Application *>(qApp);
        QFileOpenEvent first(QUrl::fromLocalFile(path));
        QApplication::sendEvent(qApp, &first);
        app->acceptFiles(&w);
        w.show();
        flush();
        check(w.path == path && w.editor() && w.docs->count() == 2 && !w.palettePane->isVisible(),
              "启动文件与代码页");
        auto before = w.editor();
        auto request = [&](const Str &file) {
            QFileOpenEvent event(file);
            QApplication::sendEvent(qApp, &event);
            flush();
        };
        request(temp.filePath("不存在.e"));
        check(w.path == path && w.editor() == before && !w.log->toPlainText().isEmpty(),
              "打开失败应保留工程并显示错误");
        before->textEdit()->appendPlainText("' 未保存的修改");
        check(w.modified, "输入文本后文档有变动");
        request(path);
        check(w.editor() == before && w.editor()->source().contains("未保存的修改"),
              "重复文件通知应保留编辑内容");
        bool asked = false;
        auto answer = [&](QDialogButtonBox::StandardButton value) {
            QTimer::singleShot(0, &w, [&, value] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto buttons = dialog->findChild<QDialogButtonBox *>();
                if (dialog->objectName() == "saveChanges" && buttons && buttons->button(value)) {
                    asked = true;
                    buttons->button(value)->click();
                } else
                    dialog->reject();
            });
        };
        auto alternate = temp.filePath("新程序.e");
        saveFile(alternate, encodeLegacy(Project::create("新程序", true), libraryPath()));
        answer(QDialogButtonBox::Cancel);
        request(alternate);
        check(asked && w.path == path && w.modified && w.editor() == before, "新文件请求可以取消");
        asked = false;
        answer(QDialogButtonBox::Discard);
        request(alternate);
        check(asked && w.path == alternate && !w.modified && w.editor(), "接收已运行时的易程序文件请求");
        request(path);
        check(w.path == path && !w.modified && w.editor(), "切换回工程文件");
        auto editor = w.editor();
        inputLanguage(w.symbols, w.currentFile());
        inheritedCompletion();
        languageExtensions();
        conditionalLibraryDialog();
        conditionalInput();
        signatureTable();
        flowDrawing(w.symbols, w.currentFile());
        scrollProjection(w.symbols, w.currentFile());
        horizontalNavigation();
        classicInput(w.symbols, w.currentFile());
        QApplication::setActiveWindow(&w);
        editor->textEdit()->setFocus();
        flush();
        auto edit = editor->textEdit();
        check(editor->currentWidget() == edit && edit->hasFocus() && !w.modified, "整页编辑器");
        auto original = editor->source();
        auto doc = edit->document();
        auto point = [&](int line, bool end = false) {
            auto c = QTextCursor(doc->findBlockByNumber(line - 1));
            if (end)
                c.movePosition(QTextCursor::EndOfBlock);
            return edit->cursorRect(c).bottomLeft() - QPoint(0, 8);
        };
        auto ime = [&](Str value) {
            QInputMethodEvent event;
            event.setCommitString(value);
            QApplication::sendEvent(edit, &event);
            flush();
        };
        // Single click, across a declaration and two statement lines.
        auto start = point(3);
        start.setX(6);
        auto stop = point(5, true);
        QTest::mousePress(edit->viewport(), Qt::LeftButton, Qt::NoModifier, start);
        check(edit->textCursor().blockNumber() == 2, "单击声明表格定位");
        QMouseEvent move(QEvent::MouseMove, stop, Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(edit->viewport(), &move);
        QTest::mouseRelease(edit->viewport(), Qt::LeftButton, Qt::NoModifier, stop);
        auto selection = edit->textCursor().selectedText();
        check(selection.contains("_按钮1_被单击") && selection.contains("再问候一次"),
              "跨声明和多行语句拖选 " + selection);
        editor->transfer(1);
        check(QApplication::clipboard()->text().contains("生成问候语"), "复制多行");
        QApplication::clipboard()->setText("_按钮1_被单击\n标签1.标题 ＝ “表格编辑”\n按钮1.标题 ＝ “粘贴”");
        editor->transfer(2);
        check(w.modified && editor->source().contains("粘贴") && !editor->source().contains("生成问候语"),
              "多行粘贴");
        w.codeView(true);
        check(editor->source().contains("表格编辑") && editor->currentWidget() == edit,
              "切换时保留同一文档");
        editor->undo();
        check(editor->source() == original, "一次撤销整个粘贴");
        w.codeView(false);
        flush();
        QTest::mouseClick(edit->viewport(), Qt::LeftButton, Qt::NoModifier, start);
        QTest::keyClick(edit, Qt::Key_End);
        QInputMethodEvent composition("test", {});
        QApplication::sendEvent(edit, &composition);
        check(editor->source() == original, "中文输入法组词不改源码");
        ime("测试");
        check(editor->source().contains(".子程序 _按钮1_被单击测试"), "声明表格输入中文");
        w.sync();
        editor->undo();
        flush();
        w.sync();
        check(editor->source() == original && utf8(w.project.files.value(w.currentFile())) == original,
              "编译同步后撤销声明名称");
        editor->go(3);
        QTest::keyClick(edit, Qt::Key_Tab);
        editor->complete();
        flush();
        auto types = edit->findChild<QTreeWidget *>("completion");
        auto texts = types->findItems("文本型", Qt::MatchExactly);
        check(types->isVisible() && !texts.isEmpty() && editor->source() == original, "空声明列的类型补全");
        types->setCurrentItem(texts.first());
        QTest::keyClick(edit, Qt::Key_Return);
        check(editor->source().contains(".子程序 _按钮1_被单击, 文本型"), "选定补全后写入缺失列");
        editor->undo();
        flush();
        editor->go(3);
        QTest::keyClick(edit, Qt::Key_Tab);
        ime("整数型");
        check(editor->source().contains(".子程序 _按钮1_被单击, 整数型"),
              "Tab 编辑返回类型 " + editor->source());
        editor->undo();
        check(editor->source() == original, "一次撤销返回类型及自动补入的分隔符");
        editor->go(3);
        editor->toggleFold();
        flush();
        check(!doc->findBlockByNumber(3).isVisible() && editor->source() == original,
              "折叠子程序保留源文本");
        check(editor->search("再问候一次") && doc->findBlockByNumber(4).isVisible(), "查找自动展开");
        editor->go(3);
        editor->toggleFold();
        w.codeView(true);
        check(doc->findBlockByNumber(3).isVisible(), "源码模式显示所有折叠行");
        w.codeView(false);
        editor->unfoldAll();
        editor->go(5);
        QTest::keyClick(edit, Qt::Key_End);
        QTest::keyClick(edit, Qt::Key_Return);
        ime("标签1.");
        QTest::qWait(170);
        auto popup = edit->findChild<QTreeWidget *>("completion");
        check(popup && popup->isVisible() && !popup->findItems("标题", Qt::MatchExactly).isEmpty(),
              "对象成员自动补全");
        ime("bt");
        editor->complete();
        check(popup->currentItem() && popup->currentItem()->text(0) == "标题", "属性按名称匹配");
        QTest::keyClick(edit, Qt::Key_Tab);
        check(edit->textCursor().block().text() == "标签1.标题", "Tab 确认补全");
        ime(" ＝ scwhy");
        editor->complete();
        check(popup->isVisible() && popup->currentItem()->text(0) == "生成问候语", "跨文件拼音补全");
        QTest::keyClick(edit, Qt::Key_Return);
        auto tip = edit->findChild<QLabel *>("signature");
        check(edit->textCursor().block().text() == "标签1.标题 ＝ 生成问候语 ()" && tip &&
                  tip->isVisible() && tip->text().contains("名字 文本型"),
              "函数补全与签名");
        QTest::keyClick(edit, Qt::Key_Escape);
        check(!tip->isVisible(), "关闭参数提示");
        auto queries = [&](const Str &s) {
            return w.symbols.lookup(w.currentFile(), 4, s, s.size(), true);
        };
        auto contains = [](const Suggestions &s, Str name) {
            for (auto &e : s.entries)
                if (e.name == name)
                    return true;
            return false;
        };
        check(contains(queries("编辑框1."), "加入文本") && !contains(queries("编辑框1."), "画点"),
              "对象类型过滤");
        check(contains(queries("编辑框1."), "获取焦点"), "通用窗口命令");
        check(contains(queries("#hs"), "红色"), "常量补全");
        check(contains(queries(".支持库 icon"), "iconv") && contains(queries(".支持库 农历"), "CnCalendar"),
              "支持库按文件名和库名补全");
        check(contains(queries("shengchengwenhouyu"), "生成问候语") &&
                  contains(queries("chongdingyishuzu"), "重定义数组") &&
                  contains(queries("zhongdingyi"), "重定义数组"),
              "全拼及多音字补全");
        check(contains(queries(".局部变量 a, wb"), "文本型") && !contains(queries(".参数 a, "), "按钮1"),
              "声明类型过滤");
        check(contains(queries(".jc"), "计次循环首"), "流程控制补全");
        check(queries("' 标签1.").entries.isEmpty() && queries("标签1.标题 ＝ “文").entries.isEmpty(),
              "字符串和注释内不补全");
        auto sig = queries("寻找文本 (到文本 (1), “，”, ").signature;
        check(sig.contains("第 3 个参数") && sig.contains("起始搜寻位置"), "嵌套调用参数 " + sig);
        auto line = edit->textCursor();
        line.movePosition(QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor, 3);
        edit->setTextCursor(line);
        editor->definition();
        flush();
        check(w.editor() != editor &&
                  w.editor()->textEdit()->textCursor().block().text().contains(".子程序 生成问候语"),
              "跨文件转到定义");
        w.removePage(w.docs->currentIndex());
        flush();
        check(w.editor() == editor, "转到定义后关闭");
        for (int i = 0; i < 12 && editor->source() != original; ++i)
            editor->undo();
        check(editor->source() == original, "编辑后完整撤销");
        editor->go(5);
        QTest::keyClick(edit, Qt::Key_End);
        QTest::keyClick(edit, Qt::Key_Return);
        ime(".如果真 (真)");
        QTest::keyClick(edit, Qt::Key_Return);
        check(editor->source().contains(".如果真 (真)\n    \n.如果真结束"), "结构补全缩进");
        for (int i = 0; i < 6 && editor->source() != original; ++i)
            editor->undo();
        check(editor->source() == original, "结构补全撤销");
        w.formView();
        flush();
        auto d = w.designer();
        check(d && w.palettePane->isVisible() && w.left->currentIndex() == 2, "窗口与组件箱");
        auto count = d->data()["组件"].toArray().size();
        auto tool = w.findChild<QToolButton *>("tool_按钮");
        check(tool, "按钮工具");
        QTest::mouseClick(tool, Qt::LeftButton);
        QTest::mousePress(d->viewport(), Qt::LeftButton, Qt::NoModifier, {35, 180});
        QTest::mouseMove(d->viewport(), {123, 216});
        QTest::mouseRelease(d->viewport(), Qt::LeftButton, Qt::NoModifier, {123, 216});
        flush();
        check(d->data()["组件"].toArray().size() == count + 1 && d->selected()["名称"] == "按钮2",
              "画出按钮");
        auto title = w.props->findItems("标题", Qt::MatchExactly);
        check(!title.isEmpty(), "标题属性");
        w.props->item(title.first()->row(), 1)->setText("按这里");
        flush();
        check(d->selected()["标题"] == "按这里", "修改属性");
        d->undo();
        check(d->data()["组件"].toArray().last().toObject()["标题"] == "按钮", "撤销属性");
        d->redo();
        d->select(count);
        check(d->selected()["标题"] == "按这里", "重做属性");
        w.project.add(
            "资源", "资源/测试图片.bmp",
            Bytes::fromHex(
                "424d46000000000000003600000028000000020000000200000001001800000000001000000000000000000000000000000000000000ff0000ffffff00000000ff00ff000000"));
        auto choose = [&](bool confirm) {
            bool selected = false;
            auto button = w.props->findChild<QPushButton *>("edit_图片");
            check(button, "图片属性编辑入口");
            QTimer::singleShot(0, &w, [&] {
                auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dialog)
                    return;
                auto list = dialog->findChild<QListWidget *>("assetList");
                auto preview = dialog->findChild<QLabel *>("assetPreview");
                if (list && preview)
                    for (int i = 0; i < list->count(); ++i) {
                        if (list->item(i)->text() != "测试图片.bmp")
                            continue;
                        list->setCurrentRow(i);
                        selected = preview->pixmap(Qt::ReturnByValue).size() == QSize(2, 2);
                    }
                if (confirm)
                    dialog->accept();
                else
                    dialog->reject();
            });
            button->click();
            flush();
            check(selected, "资源选择器预览");
        };
        choose(false);
        check(d->selected()["图片"].toString().isEmpty(), "取消资源选择");
        choose(true);
        check(d->selected()["图片"] == "资源/测试图片.bmp", "绑定图片资源");
        d->undo();
        check(d->selected()["图片"].toString().isEmpty(), "撤销图片变更");
        d->redo();
        d->select(count);
        auto oldLeft = d->selected()["左边"].toInt();
        QTest::keyClick(d, Qt::Key_Right);
        check(d->selected()["左边"].toInt() == oldLeft + 1, "键盘移动");
        QTest::mouseDClick(d->viewport(), Qt::LeftButton, Qt::NoModifier, {65, 190});
        flush();
        check(w.editor() == editor && editor->source().contains(".子程序 _按钮2_被单击"), "创建事件子程序");
        editor->appendText("标签1.标题 ＝ “点到了”\n");
        check(w.save(false), "保存工程");
        auto saved = Project::read(path);
        auto src = saved.files[saved.paths("源码").first()];
        check(src.count(".子程序 _按钮2_被单击") == 1 && src.contains("点到了"), "保存的事件与源码");
        auto obj = json(saved.files[saved.paths("窗口").first()])["组件"].toArray().last().toObject();
        check(obj["标题"] == "按这里" && obj["左边"].toInt() == oldLeft + 1, "保存的组件");
        auto bytes = encodeLegacy(saved, libraryPath());
        auto restored = decodeLegacy(bytes, libraryPath());
        check(restored.files[restored.paths("源码").first()].contains("点到了"), "回写旧格式");
        auto pic = json(restored.files[restored.paths("窗口").first()])["组件"]
                       .toArray()
                       .last()
                       .toObject()["图片"]
                       .toString();
        check(!pic.isEmpty() && restored.files.value(pic) == saved.files["资源/测试图片.bmp"],
              "保存按钮图片到旧格式");
        w.runArguments = QStringList{"--ecc-test", "--click=按钮2", "--read=标签1.标题"};
        w.runAction->trigger();
        QElapsedTimer timer;
        timer.start();
        while (w.stopAction->isEnabled() && timer.elapsed() < 30000)
            QTest::qWait(15);
        auto log = w.log->toPlainText();
        check(log.contains("点到了") && log.contains("退出码 0"), "IDE 编译运行\n" + log);
        check(!w.modified, "启动程序不应改动源码");
        w.removePage(w.docs->currentIndex());
        check(w.designer(), "切换回设计页");
        w.designer()->add("选择列表框", {15, 40, 125, 70});
        flush();
        auto listButton = w.props->findChild<QPushButton *>("edit_列表项目");
        check(listButton, "列表项目编辑按钮");
        bool edited = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (auto items = dialog->findChild<QPlainTextEdit *>("listEditor")) {
                items->setPlainText("苹果\n梨子\n西瓜");
                edited = true;
            }
            dialog->findChild<QDialogButtonBox *>()->buttons().first()->click();
        });
        listButton->click();
        flush();
        check(edited && w.designer()->selected()["列表项目"].toArray().size() == 3, "属性表编辑列表项目");
        auto valuesButton = w.props->findChild<QPushButton *>("edit_项目数值");
        check(valuesButton, "列表项目数值按钮");
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            if (auto items = dialog->findChild<QPlainTextEdit *>("listEditor"))
                items->setPlainText("-1\n\n234");
            dialog->findChild<QDialogButtonBox *>()->buttons().first()->click();
        });
        valuesButton->click();
        flush();
        check(w.designer()->selected()["项目数值"].toArray() == List{-1, 0, 234}, "列表数值按整数保存");
        w.designer()->undo();
        w.designer()->undo();
        w.designer()->undo();
        w.designer()->select(count);
        w.goToEvent("鼠标左键被按下");
        flush();
        check(
            w.editor()->source().contains(
                "_按钮2_鼠标左键被按下, 逻辑型\n.参数 横向位置, 整数型\n.参数 纵向位置, 整数型\n.参数 功能键状态, 整数型"),
            "生成事件参数与返回值");
        check(w.save(false), "保存事件声明");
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
            check(contains(query("数据."), "取文本") && contains(query("数据."), "取对象") &&
                      contains(query(".局部变量 甲, krnln."), "对象"),
                  "新旧工程都要补全 COM 类型和取对象方法");
            check(nativeDefinition(core, 616).file.endsWith("variants.cpp") &&
                      libraryCommandHelp(core, 616, "变体型").contains("COM"),
                  "变体型提供 Windows COM 接口说明和实现跳转");
        }
        index.reset(saved, {nativeLibrary("CnCalendar"), nativeLibrary("iext2")});
        Str prefix = "取交节气时刻 (2024, #节气.";
        auto entries = index.lookup(saved.paths("源码").first(), 3, prefix, prefix.size(), true);
        check(entries.entries.size() == 24 && entries.signature.contains("节气序号"),
              "支持库枚举补全和签名");
        index.reset(saved, {nativeLibrary("RegEx"), nativeLibrary("DeelxRegEx")});
        index.update(
            "查找.ecc",
            ".程序集 示例\n.子程序 运行\n.局部变量 模式, 正则表达式DEELX\n.局部变量 正则, 正则表达式\n");
        auto regexQuery = [&](const Str &s) {
            return index.lookup("查找.ecc", 5, s, s.size(), true);
        };
        auto resultMethods = regexQuery("模式.搜索全部 (变量, )[1].");
        check(contains(resultMethods, "取匹配文本") && contains(resultMethods, "获取分组开始位置") &&
                  !contains(resultMethods, "创建") && !contains(resultMethods, "复制构造"),
              "支持库对象返回数组的链式补全");
        check(regexQuery("正则.搜索 (文本, ").signature.contains("起始搜索位置 整数型 ＝ 1"),
              "按原版支持库显示非空默认值");
        check(contains(regexQuery("模式.创建 (文本, #正则常量.hl"), "忽略大小写"), "非连续枚举值补全");
        check(!contains(regexQuery("模式."), "对象匹配") && !contains(regexQuery("模式."), "释放字符串") &&
                  contains(regexQuery("模式."), "搜索全部"),
              "源码支持库隐藏旧接口仍保留公开成员");
        index.reset(saved, {nativeLibrary("eCalc")});
        index.update("查找.ecc",
                     ".程序集 计算\n.子程序 运行\n.局部变量 数, 大数\n.局部变量 算, 矩阵运算\n");
        check(contains(regexQuery("数."), "四舍五入") && !contains(regexQuery("数."), "求次方") &&
                  !contains(regexQuery("数."), "大数复制构造") && contains(regexQuery("算."), "矩阵相乘") &&
                  !contains(regexQuery("算."), "复矩阵相乘"),
              "数值库只提示原版公开方法");
        index.update("查找.ecc",
                     ".程序集 使用\n.子程序 运行\n.局部变量 本地, 傅立叶变换\n"
                     ".局部变量 来自库, eCalc.傅立叶变换\n\n.类 傅立叶变换\n.子程序 包装方法, , 公开\n");
        check(contains(regexQuery(".局部变量 库, eCALC.flybh"), "傅立叶变换") &&
                  contains(regexQuery("来自库."), "求傅立叶变换") &&
                  !contains(regexQuery("来自库."), "包装方法") &&
                  contains(regexQuery("本地."), "包装方法") &&
                  !contains(regexQuery("本地."), "求傅立叶变换"),
              "同名包装类与支持库类型的作用域互相独立");
        w.open(path);
        check(w.editor() && w.editor()->source().contains("点到了"), "重新打开工程");
        w.codeView(true);
        auto raw = w.editor()->textEdit();
        auto unchanged = w.editor()->source();
        auto pos = raw->textCursor();
        pos.movePosition(QTextCursor::Start);
        pos.movePosition(QTextCursor::NextBlock);
        pos.insertText(".支持库 iconv\n");
        auto indexed = [&] {
            return QTest::qWaitFor(
                [&] { return !w.reindex.isActive() && !w.dependencyScan.valid() && !w.scanPending; }, 5000);
        };
        check(indexed() && contains(queries("编码转"), "编码转换") &&
                  w.dependencies.nativeTargets() == allPlatforms(),
              "即时加载支持库补全");
        w.editor()->undo();
        check(indexed() && w.editor()->source() == unchanged && !contains(queries("编码转"), "编码转换"),
              "撤销支持库声明同步索引");
        check(w.save(false), "保存恢复后的引用");
        Dependencies::addNativeLibrary(w.project, "iext2");
        w.fillLibrary();
        auto groups = w.componentGroup;
        int ext = groups->findText("扩展界面支持库二");
        check(ext > 0, "扩展支持库组件箱");
        groups->setCurrentIndex(ext);
        check(w.findChild<QToolButton *>("tool_超级按钮") && w.findChild<QToolButton *>("tool_分隔条"),
              "已移植的扩展组件可用");
        auto programData = w.program->topLevelItem(0);
        check(programData && programData->text(0) == "程序数据" &&
                  !w.program->findItems("窗口程序集1", Qt::MatchRecursive | Qt::MatchExactly).isEmpty(),
              "程序数据树");
        auto book = Project::read("examples/通讯录/通讯录.eproj");
        auto bookPath = temp.filePath("设计器/通讯录.eproj");
        book.write(bookPath);
        w.open(bookPath);
        w.formView();
        flush();
        auto design = w.designer();
        check(design, "打开多窗口通讯录");
        auto editGrid = [&](const Str &key, int row, int col, const Str &text) {
            bool updated = false;
            QTimer::singleShot(0, &w, [&] {
                auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dlg)
                    return;
                auto table = dlg->findChild<QTableWidget *>("collectionTable");
                if (!table || !table->item(row, col)) {
                    dlg->reject();
                    return;
                }
                table->item(row, col)->setText(text);
                updated = true;
                auto box = dlg->findChild<QDialogButtonBox *>();
                for (auto b : box->buttons())
                    if (box->buttonRole(b) == QDialogButtonBox::AcceptRole) {
                        b->click();
                        return;
                    }
                dlg->reject();
            });
            auto button = w.props->findChild<QPushButton *>("edit_" + key);
            check(button, "缺少项目编辑入口 " + key);
            button->click();
            flush();
            check(updated, "编辑组件选项 " + key);
        };
        design->select(-1);
        editGrid("菜单", 1, 0, "显示名片");
        check(design->data()["组件"].toArray().at(1).toObject()["标题"] == "显示名片", "编辑菜单标题");
        design->select(6);
        editGrid("项目", 2, 0, "产品组");
        check(design->selected()["项目"].toArray().at(2).toObject()["文本"] == "产品组",
              "编辑树型框层次项目");
        design->undo();
        design->select(6);
        check(design->selected()["项目"].toArray().at(2).toObject()["文本"] == "设计组", "撤销项目编辑");
        design->redo();
        design->select(7);
        editGrid("报表列", 1, 1, "124");
        editGrid("报表列", 1, 0, "部门");
        check(w.save(false), "保存扩展控件");
        auto updated = decodeLegacy(encodeLegacy(Project::read(bookPath), {}), {});
        auto controls = json(updated.files[updated.paths("窗口").first()])["组件"].toArray();
        check(controls.at(1).toObject()["标题"] == "显示名片" &&
                  controls.at(6).toObject()["项目"].toArray().at(2).toObject()["文本"] == "产品组" &&
                  controls.at(7).toObject()["报表列"].toArray().at(1).toObject()["标题"] == "部门",
              "菜单和扩展组件保存后回写 .e");
        auto module = Project::create("测试模块", false);
        module.index["类型"] = "易模块";
        module.files[module.paths("源码").first()] =
            ".版本 2\n.程序集 库\n.子程序 来自模块, 整数型, 公开\n.参数 测试参数, 整数型\n返回 (测试参数 + 5)\n";
        auto actual = temp.filePath("已找到.ec");
        auto initial = temp.filePath("缺失.ec");
        saveFile(initial, encodeLegacy(module, {}));
        auto client = Project::create("调用模块", false);
        client.files[client.paths("源码").first()] =
            ".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n调试输出 (来自模块 (8))\n返回 (0)\n";
        client.root = temp.path();
        Dependencies::addModule(client, initial);
        auto originalClient = encodeLegacy(client, {});
        client = decodeLegacy(originalClient, {});
        check(QFile::rename(initial, actual), "移动临时模块");
        auto testPath = temp.filePath("独立程序/调用模块.eproj");
        client.write(testPath);
        w.open(testPath, false);
        flush();
        constexpr auto match = Qt::MatchRecursive | Qt::MatchExactly;
        auto missingModule = w.program->findItems(" （未定位）", Qt::MatchRecursive | Qt::MatchEndsWith);
        check(missingModule.size() == 1 && missingModule.first()->parent()->text(0) == "模块引用表" &&
                  missingModule.first()->toolTip(0).contains("缺失.ec"),
              "模块引用表标明缺失模块");
        check(w.dependencies.problems().size() == 1 && w.project.paths("源码").size() == 1 &&
                  w.program->findItems("__HIDDEN_TEMP_MOD__", match).isEmpty() &&
                  w.program->findItems("来自模块", match).isEmpty() &&
                  w.libraries->findItems("来自模块", match).size() == 1 &&
                  w.libraries->findItems("缺失.ec （已保存接口）", match).size() == 1,
              "未定位的易模块接口仅在模块引用表和支持库中出现");
        check(contains(queries("lzmk"), "来自模块") &&
                  queries("来自模块 (").signature.contains("测试参数") && !w.modified &&
                  encodeLegacy(w.project, {}) == originalClient,
              "缺失模块仍提供首拼补全和签名，原程序保持不变");
        auto declaration = [&](bool cached) {
            auto edit = w.editor()->textEdit();
            auto command = edit->document()->find("来自模块");
            check(!command.isNull(), "找到模块调用位置");
            edit->setTextCursor(command);
            w.leftPane->hide();
            w.showLeft->setChecked(false);
            auto pages = w.docs->count();
            w.editor()->definition();
            flush();
            auto selected = w.libraries->currentItem();
            check(w.leftPane->isVisible() && w.left->currentWidget() == w.libraries && selected &&
                      selected->text(0) == "来自模块" && w.hint->toPlainText().contains("测试参数") &&
                      w.hint->toPlainText().contains("已保存的模块接口") == cached &&
                      pages == w.docs->count() && edit->textCursor().position() == command.position(),
                  "查看模块定义应显示对应签名，并保留调用方 " + w.hint->toPlainText());
        };
        declaration(true);
        auto two = w.project;
        auto refs = two.index.value("模块").toArray();
        refs.append("第二个.ec");
        two.index["模块"] = refs;
        w.setProject(two, {});
        flush();
        auto rows = w.program->findItems("第二个 （未定位）", match);
        check(rows.size() == 1, "第二个模块出现在模块引用表");
        auto locateFromTree = [&](QTreeWidget *tree, QTreeWidgetItem *row, const Str &filename) {
            bool selected = false;
            QTimer::singleShot(0, &w, [&] {
                auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dlg)
                    return;
                auto table = dlg->findChild<QTreeWidget *>("references");
                selected =
                    table && table->currentItem() && table->currentItem()->text(3).contains(filename);
                dlg->reject();
            });
            tree->itemActivated(row, 0);
            check(selected, "定位指定模块 " + filename);
        };
        locateFromTree(w.program, rows.first(), "第二个.ec");
        auto cached = w.libraries->findItems("缺失.ec （已保存接口）", match);
        check(cached.size() == 1, "支持库页保留第一个模块");
        locateFromTree(w.libraries, cached.first(), "缺失.ec");
        bool shown = false, chooser = false;
        QTimer watchdog;
        watchdog.setInterval(2500);
        QObject::connect(&watchdog, &QTimer::timeout, &w, [&] {
            if (auto dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
                qWarning() << "意外弹窗" << dlg->windowTitle();
                if (auto msg = qobject_cast<QMessageBox *>(dlg))
                    qWarning() << msg->text();
                dlg->reject();
            }
        });
        watchdog.start();
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto items = dialog->findChild<QTreeWidget *>("references");
            auto button = dialog->findChild<QPushButton *>("locate");
            shown = items && items->currentItem() && items->currentItem()->text(3).contains("缺失.ec") &&
                    button && button->isEnabled();
            if (shown) {
                QTimer::singleShot(30, &w, [&] {
                    auto modal = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    if (auto picker = qobject_cast<QFileDialog *>(modal)) {
                        chooser = true;
                        picker->setDirectory(temp.path());
                        picker->selectFile(actual);
                        if (auto edit = picker->findChild<QLineEdit *>("fileNameEdit"))
                            edit->setText(actual);
                        modal->accept();
                    } else if (modal)
                        modal->reject();
                });
                button->click();
            }
            dialog->accept();
        });
        w.open(testPath);
        flush();
        check(shown && chooser && w.dependencies.problems().isEmpty() && w.modified,
              Str("缺失模块定位对话框 %1 %2 %3 ").arg(shown).arg(chooser).arg(w.modified) +
                  w.dependencies.problems().join(" "));
        check(contains(queries("来自"), "来自模块") &&
                  w.libraries->findItems("来自模块", match).size() == 1 &&
                  w.libraries->findItems("缺失.ec （已保存接口）", match).isEmpty(),
              "已定位的模块替换接口缓存，只提供一次补全");
        declaration(false);
        check(w.save(false), "保存模块路径");
        w.open(testPath);
        flush();
        check(!w.modified && w.dependencies.problems().isEmpty(), "重新打开后记住模块位置");
        w.runAction->trigger();
        timer.restart();
        while (w.stopAction->isEnabled() && timer.elapsed() < 30000)
            QTest::qWait(15);
        log = w.log->toPlainText();
        check(log.contains("13") && log.contains("退出码 0"), "IDE 编译时保留相对模块路径\n" + log);
        auto broken = Project::read(testPath);
        broken.add("支持库", "支持库/依赖.elib", dump({{"名称", "缺少的支持库"}}));
        broken.write(testPath, true);
        bool libPrompt = false;
        QTimer::singleShot(0, &w, [&] {
            auto dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog)
                return;
            auto items = dialog->findChild<QTreeWidget *>("references");
            libPrompt =
                items && items->currentItem() && items->currentItem()->text(3).contains("缺少的支持库.fne");
            dialog->reject();
        });
        w.open(testPath);
        flush();
        check(libPrompt && w.editor() && !w.modified && !w.dependencies.problems().isEmpty(),
              "缺少支持库时允许继续编辑");
        debugger(w);
        w.close();
    }
};
} // namespace e::ide
int main(int argc, char **argv) {
    e::configureDisplay();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    e::ide::Application app(argc, argv);
    e::ide::classicStyle(app);
    try {
        auto args = app.arguments();
        if (args.size() == 2 && args[1] == "--scaled-tables")
            e::ide::UiTest::scaledTables();
        else if ((args.size() == 4 || (args.size() == 6 && args[4] == "--module")) && args[1] == "--f5")
            e::ide::UiTest::runProject(args[2], args[3], args.value(5));
        else if (args.size() == 3 && args[1] == "--f7-module")
            e::ide::UiTest::buildModule(args[2]);
        else if (args.size() == 3 && (args[1] == "--cmake-win32" || args[1] == "--cmake-win64"))
            e::ide::UiTest::cmakeWindows(args[2], args[1].mid(8));
        else if (args.size() == 3 && args[1] == "--cmake")
            e::ide::UiTest::cmakeProject(args[2]);
        else if (args.size() == 3 && args[1] == "--installed-kit")
            e::ide::UiTest::installedKit(args[2]);
        else if (args.size() == 3 && (args[1] == "--open-only" || args[1] == "--open-prompt"))
            e::ide::UiTest::openOnly(args[2], args[1] == "--open-prompt");
        else {
            e::ide::UiTest::run();
            std::puts("窗口设计、表格、事件、编译运行通过");
        }
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
