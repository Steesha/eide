#include "port_test.hpp"
#include "program_environment.hpp"
#include <QCoreApplication>
#include <QProcess>
#include <QTextStream>

namespace e::test {
namespace {
Str run(const Project &p, const Bytes &input, const MacroTarget &target = MacroTarget::host()) {
    BuildDirectory temp;
    require(temp.isValid(), "无法创建支持库测试目录");
    auto file = temp.filePath("port-test");
#ifdef Q_OS_WIN
    file += ".exe";
#endif
    build(p, file, false, target);
    QProcess child;
    child.setProcessEnvironment(programEnvironment(target));
    child.setWorkingDirectory(temp.path());
    child.start(file, QStringList{});
    require(child.waitForStarted(), "启动支持库测试失败 " + child.errorString());
    if (!input.isEmpty())
        require(child.write(input) == input.size(), "写入标准输入失败");
    child.closeWriteChannel();
    require(child.waitForFinished(30000), "运行支持库测试失败 " + child.errorString());
    const auto text = Str::fromUtf8(child.readAllStandardOutput()).replace("\r\n", "\n");
    require(child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0,
            "支持库测试程序退出码 " + Str::number(child.exitCode()) + "\n" + text +
                Str::fromUtf8(child.readAllStandardError()));
    return text;
}
} // namespace
void checkWidgetLibrary(const Library &lib, int methods, int controls) {
    require(!lib.sourceProject.isEmpty() && lib.implementations.size() == methods &&
                lib.nativeSymbols.size() == methods && lib.nativeWidgetCommands.size() == controls,
            lib.name + " 源码与控件命令数量不符");
    for (int i : lib.nativeWidgetCommands)
        require(lib.commands.value(i) != "???" && !lib.implementations.contains(i),
                lib.name + " 控件命令编号冲突");
    const auto file = "installed/e/lib/" + lib.name + ".fne";
    if (!QFileInfo::exists(file))
        return;
    const auto sdk = Library::fromFile(file);
    require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                lib.commands == sdk.commands && lib.group == sdk.group && lib.members == sdk.members &&
                lib.enums == sdk.enums && lib.enumOrder == sdk.enumOrder && lib.constants == sdk.constants,
            lib.name + " 类型、成员、枚举或命令编号与原版不符");
    for (int i = 0; i < sdk.commands.size(); ++i) {
        const auto original = sdk.signatures.value(i), port = lib.signatures.value(i);
        if (sdk.commands.at(i) == "???")
            continue;
        require(port.result == original.result && port.args == original.args &&
                    port.english == original.english && port.variadic == original.variadic &&
                    port.defaults == original.defaults,
                lib.name + " 方法参数与原版不符 " + Str::number(i) + " " + sdk.commands.at(i));
    }
}
void expectRun(const Str &libraries, const Str &body, const Str &expected, const Bytes &input) {
    auto p = Project::create(libraries, false);
    Str source = ".版本 2\n";
    for (auto name : libraries.split(' ', Qt::SkipEmptyParts))
        source += ".支持库 " + name + "\n";
    p.files[p.paths("源码").first()] =
        (source + ".程序集 主程序\n.子程序 _启动子程序, 整数型\n" + body + "\n").toUtf8();
    expectProject(p, expected, input);
}
void expectNative(const Project &p, const Str &expected) {
    expectTarget(p, expected, MacroTarget::host());
}
void expectTarget(const Project &p, const Str &expected, const MacroTarget &target, const Bytes &input) {
    const auto actual = run(p, input, target);
    require(actual == expected, "源码支持库调用输出不符\n" + actual + "预期输出\n" + expected);
}
void expectProject(const Project &p, const Str &expected, const Bytes &input) {
    auto libraries = p.index["名称"].toString();
    auto check = [&](const Project &program, const Str &mode) {
        auto actual = run(program, input);
        require(actual == expected,
                libraries + " " + mode + "\n实际输出\n" + actual + "\n预期输出\n" + expected);
    };
    check(p, "原生调用");
    auto raw = encodeLegacy(p, {});
    auto restored = decodeLegacy(raw, {});
    require(encodeLegacy(restored, {}) == raw, libraries + " 重新导出 .e 的内容不一致");
    check(restored, "原格式往返后调用");
}
void componentLookupTests() {
    auto p = Project::create("寻找组件");
    auto file = p.paths("窗口").first();
    auto form = json(p.files[file]);
    form["组件"] = List{Json{{"名称", "分组框1"}, {"类型", "分组框"}, {"宽度", 240}, {"高度", 130}},
                        Json{{"名称", "ABC甲"}, {"类型", "标签"}, {"标记", "2"}},
                        Json{{"名称", "标签1"}, {"类型", "标签"}, {"标记", "7"}},
                        Json{{"名称", "标签2"}, {"类型", "标签"}, {"标记", "4"}, {"父组件", "分组框1"}},
                        Json{{"名称", "时钟1"}, {"类型", "时钟"}},
                        Json{{"名称", "按钮1"}, {"类型", "按钮"}, {"父组件", "分组框1"}}};
    p.files[file] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 查, 整数型
.局部变量 组, 整数型
.局部变量 i, 整数型
.局部变量 新, 标签
查 ＝ 寻找组件 (_启动窗口)
组 ＝ 寻找组件 (分组框1)
调试输出 (取对象类型 (_启动窗口), 取组件名称 (_启动窗口) ＝ “”, 取找到组件数目 (查), 取找到组件数目 (组))
.计次循环首 (取找到组件数目 (查), i)
    调试输出 (取组件名称 (取所找到组件 (查, i － 1)))
.计次循环尾 ()
新 ＝ 取所找到组件 (组, 0)
新.标题 ＝ “结果”
清除组件寻找句柄 (组)
调试输出 (取找到组件数目 (组), 取对象类型 (新), 标签2.标题, 取找到组件数目 (查))
清除组件寻找句柄 (查)
调试输出 (寻找组件 (_启动窗口, “abc”) ＝ 0)
组 ＝ 寻找组件 (_启动窗口, “标签”, “标签”, 3, 6)
调试输出 (取找到组件数目 (组), 取组件名称 (取所找到组件 (组, 0)))
清除组件寻找句柄 (组)
调试输出 (复制窗口组件 (标签1, 新), 取组件名称 (新), 取对象类型 (新))
结束 ()
)ecc";
    expectProject(
        p,
        "窗口 真 6 2\n分组框1\nABC甲\n标签1\n标签2\n时钟1\n按钮1\n0 标签 结果 6\n真\n1 标签2\n真 标签1 标签\n");
}
void componentTests() {
    auto p = Project::create("非可视组件");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{
        {"名称", "压缩包1"}, {"类型", "ZIP压缩"}, {"左边", 4}, {"顶边", 6}, {"宽度", 32}, {"高度", 32}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 eCompress
.程序集 窗口程序集1
.程序集变量 百分比, 整数型
.子程序 __启动窗口_创建完毕
调试输出 (压缩包1.字节集压缩 ({1,2,3}, “测试.zip”, “a.dat”), 百分比)
调试输出 (本窗口.压缩包1.解压 (“测试.zip”, “out”), 文件是否存在 (“out/a.dat”))
结束 ()
.子程序 _压缩包1_压缩进度, 逻辑型
.参数 新值, 整数型
百分比 ＝ 新值
返回 (真)
.子程序 _压缩包1_解压缩进度, 逻辑型
.参数 新值, 整数型
返回 (假)
)ecc";
    expectProject(p, "1 100\n0 假\n");
}
} // namespace e::test

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using namespace e;
    using namespace e::test;
    try {
        // Use an empty SDK directory to catch accidental dependencies on disk
        // installations, even when testing inside an Easy Language checkout.
        QTemporaryDir empty;
        require(empty.isValid(), "无法创建空支持库目录");
        qputenv("ECC_LIB", empty.path().toUtf8());
        qunsetenv("ECC_LIB_PATH");
        const QMap<Str, void (*)()> tests{
            {"variants", variantsTests},
            {"structures", structuresTests},
            {"sqlite", sqliteTests},
            {"commobj", commobjTests},
            {"zip", zipTests},
            {"components", componentTests},
            {"lookup", componentLookupTests},
            {"bitmap", bitmapTests},
            {"console", consoleTests},
            {"imageconvert", imageconvertTests},
            {"cncnv", cncnvTests},
            {"edb", edbTests},
            {"ipc", ipcTests},
            {"threads", threadsTests},
            {"mysql", mysqlTests},
            {"grid", gridTests},
            {"chart", chartTests},
            {"logo", logoTests},
            {"iext6", iext6Tests},
            {"iext5", iext5Tests},
            {"eapi", eapiTests},
            {"support", supportTests},
            {"xmlrpc", xmlrpcTests},
            {"opengl", openglTests},
            {"drop", dropTests},
            {"directx", directxTests},
            {"mmedia", mmediaTests},
            {"mixer", mixerTests},
            {"film", filmTests},
            {"accordion", accordionTests},
            {"iconv", iconvTests},
            {"advancedtabs", advancedTabsTests},
            {"recording", recordingTests},
            {"regex", regexTests},
            {"retired", retiredTests},
            {"richedit", richEditTests},
            {"imagegroups", imageGroupsTests},
            {"processor", processorTests},
            {"request", requestTests},
            {"ogrelib", ogrelibTests},
            {"office", officeTests},
            {"iext", iextTests},
            {"iext2extras", iext2ExtrasTests},
            {"twain", twainTests},
            {"speech", speechTests},
            {"datasource", dataSourceTests},
            {"pop3", pop3Tests},
            {"sock", sockTests},
            {"downlib", downlibTests},
            {"isapi", isapiTests},
            {"ewizard", ewizardTests},
            {"endpoints", endpointsTests},
            {"internet", internetTests},
            {"btdownload", btdownloadTests},
            {"range", rangeTests},
            {"editcontrol", editcontrolTests},
            {"java", javaTests},
            {"phone", phoneTests},
            {"wnet", wnetTests},
            {"xp", xpTests},
            {"shellex", shellexTests},
            {"figures", figuresTests},
            {"codeedit", codeeditTests},
            {"vectorframe", vectorframeTests},
            {"htmlview", htmlviewTests},
            {"wedb", wedbTests},
            {"vclbase", vclbaseTests},
            {"jedi", jediTests},
            {"extmenu", extmenuTests},
            {"oa", oaTests},
            {"script", scriptTests},
            {"xml", xmlTests},
        };
        auto names = app.arguments().mid(1);
        if (names.isEmpty())
            names = tests.keys();
        for (const auto &name : names) {
            require(tests.contains(name), "未知测试 " + name);
            tests.value(name)();
            QTextStream(stdout) << name << QStringLiteral(" 通过") << Qt::endl;
        }
    } catch (const std::exception &x) {
        QTextStream(stderr) << Str::fromUtf8(x.what()) << Qt::endl;
        return 1;
    }
    return 0;
}
