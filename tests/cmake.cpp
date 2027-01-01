#include "cmake_paths.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QDirIterator>
#include <QFile>
#include <QProcess>
#include <QTextStream>

using namespace e;
namespace {
#ifdef Q_OS_WIN
const Str exe = ".exe";
#else
const Str exe;
#endif
void integration(const QStringList &args) {
    require(
        cmakeDefaultGenerator("  Ninja = build\r\n* Visual Studio 17 2022 = build\r\n") ==
                "Visual Studio 17 2022" &&
            visualStudioOptions(cmakeDefaultGenerator("  Visual Studio 17 2022 = build\n* Ninja = build"))
                .isEmpty() &&
            visualStudioOptions(cmakeDefaultGenerator("unknown")).isEmpty(),
        "默认生成器只向 Visual Studio 传递平台参数");
    const Str diagnostic = "源码/程序集1.ecc:7  未声明的变量 测试值";
    auto frame = "  ECC_LOG=hex:" + Str::fromLatin1(diagnostic.toUtf8().toHex()) + "\r\n";
    for (int i = 0; i <= frame.size(); ++i) {
        Str pending;
        auto result = cmakeBuildMessages(pending, "start\n" + frame.left(i), false);
        result += cmakeBuildMessages(pending, frame.mid(i) + "end", true);
        require(result == "start\n" + diagnostic + "\nend" && pending.isEmpty(), "分块接收中文构建消息");
    }
    require(cmakeReportedPath("hex:ef").isEmpty() && cmakeReportedPath("hex:00").isEmpty() &&
                cmakeReportedPath("hex:61g").isEmpty(),
            "非法的路径编码");
    // MSBuild excludes temporary paths from dependency tracking (MSB8029).
    auto base =
        args.at(2).startsWith("Visual Studio") ? QCoreApplication::applicationDirPath() : QDir::tempPath();
    BuildDirectory temp(QDir(base).filePath("e_cmake_tests-XXXXXX"));
    require(temp.isValid(), "无法创建测试目录");
    auto root = temp.filePath("易语言 CMake");
    auto project = root + "/示例 程序.eproj";
    auto kit = QCoreApplication::applicationDirPath(), ecc = kit + "/ecc" + exe;
    auto cmake = args.at(1), generator = args.at(2);
    auto run = [&](const Str &tool, const QStringList &argv, bool success = true) {
        QProcess process;
        process.setWorkingDirectory(root);
        // Program output is a byte-for-byte contract. In particular a
        // delayed Windows temp-directory cleanup can emit a Qt warning on
        // stderr after a successful run. Preserve it for failure diagnostics.
        const bool runProgram = tool == ecc && argv.value(0) == "run" && success;
        if (!runProgram)
            process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(tool, argv);
        require(process.waitForStarted() && process.waitForFinished(90000),
                "无法执行 " + tool + "  " + process.errorString());
        auto output = Str::fromUtf8(process.readAllStandardOutput()).replace("\r\n", "\n");
        const auto warnings = runProgram ? Str::fromUtf8(process.readAllStandardError()) : Str{};
        require(process.exitStatus() == QProcess::NormalExit && (process.exitCode() == 0) == success,
                tool + " " + argv.join(" ") + "  退出码 " + Str::number(process.exitCode()) + "\n" +
                    output + warnings);
        if (!warnings.isEmpty())
            QTextStream(stderr) << warnings;
        return output;
    };
    auto p = Project::read("examples/循环求和/循环求和.eproj");
    p.add("资源", "资源/数字.bin", "12");
    p.write(project);
    auto invalidSource = root + "/错误汇总.ecc";
    saveFile(invalidSource, Str(".版本 2\n.程序集 自检\n.子程序 _启动子程序, 整数型\n返回 (0)\n"
                                ".子程序 首项\n缺少名称 ()\n不应出现 ()\n"
                                ".子程序 次项\n取主机名 (1)\n")
                                .toUtf8());
    auto errors = run(ecc, {"check", invalidSource, "--target", "win32", "--keep-going"}, false);
    require(errors.contains("找不到命令或子程序 缺少名称") && errors.contains("取主机名 参数数量") &&
                errors.contains("2 个子程序检查失败") && !errors.contains("不应出现"),
            "批量检查应显示多处错误并返回非零状态\n" + errors);
    require(run(ecc, {"check", project, "--target", "legacy", "--keep-going"}, false)
                .contains("仅用于原生检查"),
            "原格式检查不能与批量原生检查混用");
    require(QFile::remove(invalidSource), "无法清理错误汇总测试源码");
    auto inventory = json(run(ecc, {"ports", "--json"}).toUtf8());
    bool foundSource = false, foundComponent = false;
    for (auto entry : inventory["支持库"].toArray()) {
        auto item = entry.toObject();
        if (item["名称"] == "iconv")
            foundSource = item["源码命令"].toInt() > 0 && QFileInfo::exists(item["工程"].toString());
        if (item["名称"] == "ExtMenu")
            foundComponent = item["组件"].toArray().contains("超级菜单");
    }
    require(foundSource && foundComponent && inventory["源码支持库"].toInt() > 0,
            "支持库实现、组件和源码入口");
    auto paths = json(run(ecc, {"library", kit + "/support/WNet/WNet.eproj", "--json"}).toUtf8());
    require(paths["命令平台"].toObject().size() == 2 &&
                paths["命令平台"].toObject()["10"].toArray() == List{"Windows"},
            "按编号报告来源库的命令平台");
    auto wrapper = json(run(ecc, {"library", kit + "/support/iconv/iconv.eproj", "--json"}).toUtf8());
    bool navigable = false;
    for (auto value : wrapper["实现位置"].toObject()) {
        const auto definition = value.toObject();
        const auto path = definition["源码"].toString();
        const int line = definition["行号"].toInt();
        if (definition["子程序"] == "编码转换" && line > 0 && QFileInfo::exists(path))
            navigable = readFile(path).split('\n').value(line - 1).startsWith(".子程序 编码转换,");
    }
    require(navigable, "ECC 返回可以打开的实际命令定义");
    run(ecc, {"ports", temp.path()}, false);
    auto cli = root + "/参数.ecc";
    saveFile(cli, R"ecc(.版本 2
.程序集 命令行
.子程序 _启动子程序, 整数型
.局部变量 参数表, 文本型, , "0"
.局部变量 下标, 整数型
#ifdef PREFIX
标准输出 (, 到文本 (PREFIX))
#endif
取命令行 (参数表)
.计次循环首 (取数组成员数 (参数表), 下标)
    标准输出 (, “|” ＋ 参数表[下标])
.计次循环尾 ()
返回 (0)
)ecc");
    require(run(ecc, {"run", cli, "-D", "PREFIX=3", "--", "--target", "win64", "-DPREFIX=5", "--"}) ==
                "3|--target|win64|-DPREFIX=5|--",
            "显式分隔符之后的程序参数应原样传递");
    require(run(ecc, {"run", cli, "-DPREFIX=1", "first", "-DPREFIX=9", "--target=win32"}) ==
                "1|first|-DPREFIX=9|--target=win32",
            "遇到程序参数后不能继续解析编译选项");
    require(run(ecc, {"run", cli, "--", "传入 𠀀", "", R"(a"b)", "结束"}) == u8R"(|传入 𠀀||a"b|结束)",
            "命令行必须保留非本地代码页字符、空参数、空格和引号");
    auto environment = root + "/环境项.ecc";
    saveFile(environment, R"ecc(.版本 2
.支持库 ePlatform
.程序集 自检
.子程序 _启动子程序, 整数型
.局部变量 值表, 文本型, , "0"
.局部变量 成功, 逻辑型
.局部变量 键, 文本型
取命令行 (值表)
.如果真 (取数组成员数 (值表) ≠ 1 或 值表[1] ≠ “--ecc-test”)
    返回 (1)
.如果真结束
键 ＝ “ECC_环境测试项”
调试输出 (系统写环境项 (真, 键, “%测试%=𠀀”), 系统写环境项 (假, 键, “系统”))
值表 ＝ 系统取环境项列表 (真, 成功)
调试输出 (成功, 取数组成员数 (值表), 值表[1], 系统读环境项 (假, 键))
调试输出 (系统删除环境项 (真, 键), 系统删除环境项 (真, 键), 系统读环境项 (假, 键))
调试输出 (系统写环境项 (真, “”, “无效”), 系统写环境项 (真, “a=b”, “无效”))
返回 (0)
)ecc");
    require(run(ecc, {"run", environment, "--", "--ecc-test"}) ==
                "真 真\n真 1 ECC_环境测试项=%测试%=𠀀 系统\n真 假 系统\n假 假\n",
            "隔离环境项的范围、枚举和删除");
    run(ecc, {"run", cli, "--target", exe.isEmpty() ? "win64" : "macos-arm64"}, false);
    run(ecc, {"preprocess", cli, "--targte", "win32"}, false);
    run(ecc, {"preprocess", cli, "--target=win32", "--target", "win64"}, false);
    {
        auto sample = Project::create("目标", false);
        sample.index["编译目标"] = "win32";
        sample.files[sample.editableSources().first()] = R"ecc(.版本 2
.程序集 示例
.子程序 _启动子程序, 整数型
#ifdef WIN32
返回 (32)
#else
返回 (64)
#endif
)ecc";
        auto file = root + "/目标/示例.eproj";
        sample.write(file);
        require(run(ecc, {"preprocess", file}).contains("返回 (32)") &&
                    run(ecc, {"preprocess", file, "--target", "win64"}).contains("返回 (64)"),
                "默认预处理目标随工程，命令行显式目标优先");
    }
    run(ecc, {"inputs", project, "--scan", "-D"}, false);
    run(ecc, {"check", project, "--module", "--replace-output"}, false);
    run(ecc, {"export", project, root + "/错误.e", "--replace-output"}, false);
    require(!QFileInfo::exists(root + "/错误.e"), "不支持的覆盖选项不能创建输出");
    run(ecc, {"ir", cli, "--debug", "-o", root + "/参数.ll", "-DPREFIX=8"});
    require(!readFile(root + "/参数.ll").isEmpty(), "带 -o 的 LLVM 输出与宏、调试选项应可组合使用");
    saveFile(project, projectText(p.index) + ".宏定义\nA=1\n");
    require(run(ecc, {"preprocess", project, "-DB"}, false).contains("宏定义"),
            "命令行 -D 不能覆盖工程中格式错误的宏定义");
    saveFile(project, projectText(p.index));
    auto lists = root + "/CMakeLists.txt";
    run(ecc, {"cmake", project});
    auto initial = readFile(lists);
    run(ecc, {"cmake", project}, false);
    require(initial == readFile(lists) && !initial.contains(kit.toUtf8()),
            "CMakeLists.txt 需可移植且不能覆盖");
    auto configure = [&] {
        QStringList args{"-S",
                         root,
                         "-B",
                         "out",
                         "-G",
                         generator,
                         "-DEasyLanguage_DIR=" + kit,
                         "-DCMAKE_BUILD_TYPE=Release"};
        args << visualStudioOptions(generator);
        run(cmake, args);
    };
    auto build = [&](Str target = "app_ecc_path", Str config = "Release", bool success = true) {
        return run(cmake, {"--build", "out", "--config", config, "--target", target}, success);
    };
    auto program = [&](const Str &output, Str name = "示例 程序") {
        for (auto &line : output.split('\n'))
            if (line.trimmed().startsWith("ECC_RUN=")) {
                auto path = cmakeReportedPath(line.trimmed().mid(8));
                if (QFileInfo(path).isFile() && QFileInfo(path).fileName() == name + exe)
                    return path;
            }
        fail("无法取得 CMake 产物\n" + output);
    };
    configure();
    auto path = program(build());
    require(run(path, {}) == "合计为 28\n", "CMake 可执行程序");
    {
        auto calc = Project::createModule("计算");
        auto child = root + "/子目录/计算.eproj";
        auto file = calc.paths("源码").first();
        calc.files[file] = ".版本 2\n.程序集 库\n.子程序 公开计算, 整数型, 公开\n返回 (41)\n";
        calc.write(child);
        saveFile(root + "/子目录/CMakeLists.txt",
                 "easy_add_source_module(math_source PROJECT 计算.eproj OUTPUT_NAME 计算模块)\n");
        auto consumer = Project::create("使用源码", false);
        auto sourceProject = root + "/直接引用/调用.eproj";
        consumer.files[consumer.paths("源码").first()] =
            ".版本 2\n.程序集 程序\n.子程序 _启动子程序, 整数型\n"
            "标准输出 (, 到文本 (公开计算 () ＋ 1))\n返回 (0)\n";
        consumer.write(sourceProject);
        saveFile(
            lists,
            initial +
                "\nadd_subdirectory(子目录)\n"
                "easy_add_executable(source_client PROJECT 直接引用/调用.eproj MODULES math_source)\n");
        configure();
        auto target = program(build("source_client_ecc_path"), "source_client");
        require(run(target, {}) == "42" && !QFileInfo::exists(root + "/out/modules/Release/math_source.ec"),
                "CMake 子目录源码模块无需中间 .ec");
        build("math_source");
        QDirIterator archive(root + "/out", {"*计算模块.lib", "*计算模块.a"}, QDir::Files,
                             QDirIterator::Subdirectories);
        require(archive.hasNext(), "显式构建源码模块应按 OUTPUT_NAME 生成静态库");
        run(ecc, {"add", sourceProject, child});
        require(!readFile(sourceProject).contains(root.toUtf8()) &&
                    run(ecc, {"run", sourceProject}) == "42",
                "直接添加源码模块后，工程以相对路径引用并运行");
        auto member = root + "/子目录/" + file;
        require(run(ecc, {"inputs", sourceProject}).contains(member), "子工程源码必须列入构建输入");
        saveFile(member, Bytes(calc.files[file]).replace("41", "51"));
        build("source_client_ecc_check");
        build("source_client");
        require(run(target, {}) == "52", "只修改模块源码就要重编，重复引用不能重复链接");
        saveFile(lists, initial);
        configure();
    }
    auto stamp = [&] {
        return QFileInfo(path).lastModified();
    };
    auto last = stamp();
    require(program(build()) == path && stamp() == last, "无更改时重复链接");
    auto changed = [&](Str what) {
        auto output = build();
        require(stamp() > last, what + " 更新未触发编译\n" + output);
        last = stamp();
    };
    p.files["资源/数字.bin"] = "34";
    p.write(project, true);
    changed("资源");
    p.files["支持库/krnln.elib"] += "\n";
    p.write(project, true);
    changed("支持库");
    p.files["源码/程序集1.ecc"].replace("合计为 ", "结果 ");
    p.write(project, true);
    changed("源码");
    require(run(path, {}) == "结果 28\n", "新源码未生效");
    p.add("源码", "源码/新文件.ecc", ".版本 2\n.程序集 其他\n");
    p.write(project, true);
    changed("项目清单");
    p.files["源码/新文件.ecc"] += "' 追踪新成员\n";
    p.write(project, true);
    changed("新增源码");
    auto mod = Project::createModule("我的模块");
    auto source = mod.paths("源码").first();
    auto module = root + "/模块/我的模块.eproj";
    mod.files[source] = R"ecc(.版本 2
#ifndef WIN32
#error 模块必须按 Windows x86 展开
#endif
#ifndef MODULE_VALUE
#error 缺少模块配置
#endif
#ifndef MODULE_PROPERTY
#error 缺少模块属性
#endif
.程序集 工具
.子程序 取值, 整数型, 公开
返回 (72 ＋ MODULE_VALUE)
)ecc";
    mod.write(module);
    run(ecc, {"check", module, "--target", "legacy"}, false);
    require(run(ecc, {"check", module, "--target", "legacy", "-DMODULE_VALUE=1", "-DMODULE_PROPERTY"})
                .contains(".ec 生成和回读校验通过"),
            "原版模块检查应生成并回读 .ec");
    run(ecc,
        {"object", module, "--target=legacy", root + "/不可生成.obj", "-DMODULE_VALUE=1",
         "-DMODULE_PROPERTY"},
        false);
    auto withModule = root + "/旧目录/原有工程.eproj", legacy = root + "/旧目录/原有工程.e";
    auto original = root + "/旧目录/原有模块.ec";
    run(ecc, {"new", withModule, "--console"});
    saveFile(original, "keep");
    run(ecc,
        {"export", module, original, "-DMODULE_VALUE=1", "-DMODULE_PROPERTY", "--", "--target", "win64",
         "--replace-output"},
        false);
    require(readFile(original) == "keep", "导出时的多余参数不能绕过目标限制或覆盖已有文件");
    run(ecc, {"export", module, original, "-DMODULE_VALUE=1", "-DMODULE_PROPERTY", "--replace-output"});
    const auto originalBytes = readFile(original);
    require(run(ecc, {"check", original}).contains(".ec 生成和回读校验通过") &&
                run(ecc, {"check", original, "--target", "win32"}).contains("LLVM 校验通过") &&
                readFile(original) == originalBytes,
            "默认检查原版模块和显式 Win32 原生检查应区分，且不改写模块");
    run(ecc, {"add", withModule, original});
    run(ecc, {"export", withModule, legacy});
    auto imported = root + "/新目录/转换.eproj";
    run(ecc, {"import", legacy, imported});
    const auto compact = readFile(imported);
    auto importedIndex = Project::read(imported).index;
    auto ref = importedIndex.value("模块").toArray().first().toObject();
    const auto invalid = dump(importedIndex);
    saveFile(imported, invalid);
    require(run(ecc, {"compact", imported}, false).contains(".易工程") && readFile(imported) == invalid,
            "只读取分段工程，遇到不支持的格式不能改写文件");
    auto crlf = compact;
    saveFile(imported, "\xef\xbb\xbf" + crlf.replace("\n", "\r\n"));
    run(ecc, {"compact", imported});
    require(readFile(imported) == compact && compact.startsWith(".易工程 3, ") &&
                readProjectIndex(compact) == importedIndex,
            "整理换行后与新导入的分段工程一致");
    run(ecc, {"compact", imported});
    require(readFile(imported) == compact, "重复精简不能改变工程内容");
    run(ecc, {"compact", legacy}, false);
    require(QFileInfo(QFileInfo(imported).dir(), ref["路径"].toString()) == QFileInfo(original),
            "跨目录导入工程后应可找到原来的易模块");
    run(ecc, {"export", imported, root + "/还原.e"});
    require(readFile(legacy) == readFile(root + "/还原.e"), "跨目录转换不应改写旧工程中的模块路径");
    auto client = Project::create("调用", false);
    client.files[client.paths("源码").first()] = R"ecc(.版本 2
#ifndef EXTRA
#error 缺少目标宏
#endif
#ifndef 已配置
#error 缺少多值生成表达式里的宏
#endif
#ifndef FROM_DEPENDENCY
#error 缺少继承的宏
#endif
.程序集 调用
.子程序 _启动子程序, 整数型
标准输出 (, 到文本 (取值 () ＋ 偏移 ＋ EXTRA))
返回 (0)
)ecc";
    auto entry = root + "/调用/调用.eproj";
    client.write(entry);
    require(run(ecc, {"inputs", entry, "--scan"}).contains("程序集1.ecc") &&
                run(ecc, {"inputs", entry}, false).contains("#error"),
            "配置扫描应容许尚未注入的目标宏，正常处理仍应报错");
    Bytes targets = initial + R"cmake(
easy_add_module(mathlib PROJECT "模块/我的模块.eproj" OUTPUT_NAME "我的 模块"
  DEFINITIONS "$<IF:$<CONFIG:Debug>,MODULE_VALUE=1,MODULE_VALUE=0>")
set_property(TARGET mathlib APPEND PROPERTY COMPILE_DEFINITIONS MODULE_PROPERTY)
add_library(auxiliary INTERFACE)
target_compile_definitions(auxiliary INTERFACE FROM_DEPENDENCY)
easy_add_executable(client PROJECT "调用/调用.eproj" MODULES mathlib
  DEFINITIONS "$<$<CONFIG:Debug>:偏移=10;已配置>" "$<$<NOT:$<CONFIG:Debug>>:偏移=5;已配置>")
target_compile_definitions(client PRIVATE "$<IF:$<CONFIG:Debug>,EXTRA=3,EXTRA=2>")
target_link_libraries(client PRIVATE auxiliary)
easy_add_executable(second PROJECT "调用/调用.eproj" OUTPUT_NAME "第二 程序"
  MODULES mathlib DEFINITIONS 偏移=7 已配置)
target_compile_definitions(second PRIVATE EXTRA=1)
target_link_libraries(second PRIVATE auxiliary)
enable_testing()
add_test(NAME sample COMMAND client)
)cmake";
    saveFile(lists, targets);
    // Make does not know a newly added target until we reconfigure.
    configure();
    auto moduleFile = root + "/out/modules/Release/我的 模块.ec";
    auto moduleTime = [&] {
        return QFileInfo(moduleFile).lastModified();
    };
    build("mathlib_ecc_check");
    require(!moduleTime().isValid(), "独立检查易模块不能创建构建产物");
    auto check = build("client_ecc_check");
    auto generated = moduleTime();
    require(generated.isValid() && !check.contains("ECC_RUN=") &&
                !QDirIterator(root + "/out", QStringList{"client" + exe}, QDir::Files,
                              QDirIterator::Subdirectories)
                     .hasNext(),
            "检查目标应只构建所需的模块，不链接或运行程序");
    auto clientExe = program(build("client_ecc_path"), "client");
    require(generated.isValid() && run(clientExe, {}) == "79", "编译出的 .ec 应直接供同一工程的目标使用");
    auto second = program(build("second_ecc_path"), "第二 程序");
    require(run(second, {}) == "80" && moduleTime() == generated,
            "同一工程由不同目标使用各自的宏且共享模块");
    mod.files[source].replace("72", "83");
    mod.write(module, true);
    build("client_ecc_path");
    require(run(clientExe, {}) == "90" && stamp() == last && moduleTime() > generated,
            "易模块增量重编影响范围不正确");
    generated = moduleTime();
    targets.replace("EXTRA=2", "EXTRA=4");
    saveFile(lists, targets);
    build("client_ecc_path");
    require(run(clientExe, {}) == "92" && moduleTime() == generated, "只修改目标宏应重编程序并复用模块");
    targets.replace("MODULE_VALUE=0", "MODULE_VALUE=2");
    saveFile(lists, targets);
    build("client_ecc_path");
    require(run(clientExe, {}) == "94" && moduleTime() > generated, "只修改模块宏应更新 .ec 并重编引用方");
    require(!Project::read(entry).index.contains("模块"), "构建不得改写源工程");
    if (generator.contains("Multi-Config") || generator.startsWith("Visual Studio") ||
        generator == "Xcode") {
        auto debug = program(build("app_ecc_path", "Debug"));
        require(debug != path && run(debug, {}) == "结果 28\n", "多配置生成器应分别构建 Debug 和 Release");
        auto debugClient = program(build("client_ecc_path", "Debug"), "client");
        require(debugClient != clientExe && run(debugClient, {}) == "97" && run(clientExe, {}) == "94" &&
                    QFileInfo::exists(root + "/out/modules/Debug/我的 模块.ec"),
                "程序和模块按配置独立展开宏");
    }
    p.files["源码/程序集1.ecc"].replace("返回 (0)", "返回 (不存在的变量)");
    p.write(project, true);
    build("app_ecc_check", "Release", false);
    require(stamp() == last, "检查失败时保留现有程序");
    build("app", "Release", false);
    require(stamp() == last, "构建失败不得覆盖可执行文件");
    p.files["源码/程序集1.ecc"].replace("不存在的变量", "0");
    p.write(project, true);
    changed("修复编译错误");
    build("clean");
    require(!QFileInfo::exists(moduleFile) && !QFileInfo::exists(clientExe), "清理应删除生成的模块和程序");
    require(run(program(build("client_ecc_path"), "client"), {}) == "94", "清理后直接构建引用方应重建模块");
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        integration(app.arguments());
        QTextStream(stdout) << Str("CMake 工程、目标宏、模块、增量编译与错误恢复通过") << Qt::endl;
    } catch (const std::exception &x) {
        QTextStream(stderr) << Str::fromUtf8(x.what()) << Qt::endl;
        return 1;
    }
}
