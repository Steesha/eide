#include "fixtures.hpp"
#include "suite.hpp"
#include <QFile>

namespace e::tests {
namespace {
void testAdjacentLibrary() {
    // Read the original interface as metadata only. Give it an isolated
    // name so no SDK installation can accidentally satisfy the reference.
    const Str sdk = "installed/e/lib/BmpOperate.fne";
    if (!QFileInfo::exists(sdk))
        return;
    QTemporaryDir temp;
    auto path = temp.filePath("支持库/独立位图.fne");
    test(temp.isValid() && QDir().mkpath(temp.filePath("支持库")) && QFile::copy(sdk, path),
         "准备相邻支持库");
    auto p = console(".局部变量 图片, 位图\n图片.取错误信息 ()\n返回 (0)");
    p.root = temp.path();
    Dependencies::addLibrary(p, path);
    for (auto ext : QStringList{"e", "ec"}) {
        if (ext == "ec")
            p.index["类型"] = "易模块";
        auto file = temp.filePath("辨认." + ext);
        auto raw = encodeLegacy(p, {});
        saveFile(file, raw);
        auto isolated = decodeLegacy(raw, {});
        test(!isolated.files.value(isolated.editableSources().first()).contains("取错误信息"),
             "测试支持库不应在内置目录");
        auto loaded = e::open(file);
        auto source = loaded.files.value(loaded.editableSources().first());
        test(source.contains("位图") && source.contains("图片.取错误信息") &&
                 Dependencies::inspect(loaded).problems().isEmpty(),
             "解码阶段从相邻目录恢复类型和命令名 " + ext);
        test(encodeLegacy(loaded, {}) == raw, "本地支持库重新导出保留编号 " + ext);
        loaded.root.clear();
        test(encodeLegacy(loaded, {}) == raw, "无支持库目录时仍可从记录还原使用的接口 " + ext);
    }
}

void testDependencies() {
    auto cross = Project::read("examples/跨平台外部命令/跨平台外部命令.eproj");
    auto allowed = Dependencies::inspect(cross);
    test(allowed.targets == allPlatforms() && !allowed.legacyErrors.isEmpty(), "多平台外部入口");
    test(run(cross) == "系统函数返回 42\n", "本机动态库调用");
    reject([&] { encodeLegacy(cross, {}); }, "不能导出");
    auto windows = console("调试输出 (取正数 (-7))\n返回 (0)");
    windows.add("源码", "系统.ecc", ".DLL命令 取正数, 整数型, “msvcrt.dll”, “abs”\n.参数 数, 整数型\n");
    auto round = decodeLegacy(encodeLegacy(windows, {}), {});
    auto unused = console("调试输出 (“不调用 取正数 (7)”)  ' 取正数 (1)\n返回 (0)");
    unused.add("源码", "系统.ecc", ".DLL命令 取正数, 整数型, “”, “abs”\n.参数 数, 整数型\n");
    auto unusedBytes = encodeLegacy(unused, {});
    auto unusedImport = decodeLegacy(unusedBytes, {});
    test(Dependencies::inspect(unusedImport).nativeTargets() == allPlatforms() &&
             encodeLegacy(unusedImport, {}) == unusedBytes,
         "未用私有 DLL 声明应保留原格式且不要求链接 Windows");
    compile(unusedImport, Output::Check);
    auto restrictions = Dependencies::inspect(round);
    test(restrictions.targets == QStringList{"Windows"} &&
             restrictions.problems("Linux").join(" ").contains("msvcrt.dll"),
         "DLL 平台限制");
#ifdef Q_OS_WIN
    test(run(round) == "7\n", "Windows DLL 调用");
#else
    reject([&] { compile(round, Output::Check); }, "仅支持 Windows");
#endif
    auto illegal = cross;
    illegal.files["源码/系统函数.ecc"].replace("libc.so.6", "错误.dll");
    reject([&] { compile(illegal, Output::Check); }, "DLL 文件只适用于 Windows");
    illegal = cross;
    illegal.files["源码/系统函数.ecc"].replace("“abs”, Linux\n.参数 数, 整数型",
                                               "“abs”, Linux\n.参数 数, 字节型");
    reject([&] { compile(illegal, Output::Check); }, "必须一致");
    auto restricted = console("返回 (0)");
    restricted.add("支持库", "支持库/示例.elib", dump({{"名称", "没有这个库"}, {"平台", "Linux"}}));
    auto linux = Dependencies::inspect(restricted);
    test(linux.targets == QStringList{"Linux"} && linux.problems().join(" ").contains("没有这个库.fne"),
         "支持库目标与缺失诊断");
    reject([&] { encodeLegacy(restricted, {}); }, "缺少 Windows");
    auto module = Project::create("计算", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] =
        ".版本 2\n.程序集 计算\n.子程序 求平方, 整数型, 公开\n.参数 n, 整数型\n返回 (n × n)\n";
    QTemporaryDir folder;
    auto path = folder.filePath("计算.ec");
    saveFile(path, encodeLegacy(module, {}));
    auto p = console("调试输出 (求平方 (12))\n返回 (0)");
    p.root = folder.path();
    Dependencies::addModule(p, path);
    test(p.index.value("模块").toArray().first().toObject()["路径"] == "计算.ec", "模块相对路径");
    test(run(p) == "144\n", "引入 .ec 并实际调用");
    auto emitted = encodeLegacy(p, {});
    auto client = decodeLegacy(emitted, {});
    client.root = folder.path();
    test(client.index.value("模块").toArray().size() == 1 && client.editableSources().size() == 1 &&
             encodeLegacy(client, {}) == emitted && run(client) == "144\n",
         "导出新模块引用并通过旧格式调用");
    reject([&] { Dependencies::addModule(p, path); }, "已存在");
    auto other = folder.filePath("迁移/例子.eproj");
    Dependencies::rebase(p, QFileInfo(other).absolutePath());
    p.write(other);
    test(run(Project::read(other)) == "144\n", "迁移工程后模块定位");
    auto missing = p;
    missing.index["模块"] = List{"缺失的模块.ec"};
    auto deps = Dependencies::inspect(missing);
    test(deps.problems().join("").contains("缺失的模块.ec"), "缺失的模块");
    reject([&] { compile(missing, Output::Check); }, "未找到");
    deps.locate(missing, deps.items.size() - 1, path);
    test(Dependencies::inspect(missing).problems().isEmpty(), "重新定位模块");
    auto libDir = libraryPath();
    if (QFileInfo::exists(libDir + "/iext.fne")) {
        auto example = console("返回 (0)");
        Dependencies::addLibrary(example, libDir + "/iext.fne");
        auto report = Dependencies::inspect(example);
        test(report.problems().isEmpty() && report.nativeTargets() == allPlatforms(),
             "未用的组件不限制目标平台");
        auto sample = Project::read("examples/窗口问候/窗口问候.eproj");
        Dependencies::addLibrary(sample, libDir + "/iext2.fne");
        auto form = sample.paths("窗口").first();
        sample.files[form].replace("\"按钮\"", "\"超级按钮\"");
        test(Dependencies::inspect(sample).nativeTargets() == allPlatforms(),
             "按用到的组件检查部分移植的支持库");
        sample.files[form].replace("\"超级按钮\"", "\"高级影像框\"");
        test(Dependencies::inspect(sample).nativeTargets() == allPlatforms(), "高级影像框使用原生播放后端");
        // A newer SDK may add controls beyond our last known ordinal.
        // Keep this a negative test as more of the real SDK is ported.
        auto futureControl = [&](Project &project) {
            for (const auto &path : project.paths("支持库")) {
                auto ref = json(project.files[path]);
                if (ref["名称"].toString() != "iext2")
                    continue;
                auto snapshot = ref["引用"].toObject();
                snapshot["类型"] = Json{{"9", "新版测试控件"}};
                ref["引用"] = snapshot;
                project.files[path] = dump(ref);
            }
        };
        futureControl(sample);
        sample.files[form].replace("\"高级影像框\"", "\"新版测试控件\"");
        auto unsupported = Dependencies::inspect(sample);
        test(unsupported.nativeTargets().isEmpty() && unsupported.problems().isEmpty() &&
                 unsupported.summary().contains("类型 新版测试控件"),
             "区分接口可用和原生组件未移植");
        reject([&] { unsupported.check("Windows"); }, "64 位原生实现");
        auto onlyType = console(".局部变量 影像, 新版测试控件\n返回 (0)");
        Dependencies::addLibrary(onlyType, libDir + "/iext2.fne");
        futureControl(onlyType);
        test(Dependencies::inspect(onlyType).nativeTargets().isEmpty(), "识别变量类型引用的未移植组件");
        reject([&] { report.locate(example, report.items.size() - 1, libDir + "/krnln.fne"); },
               "标识不匹配");
    }
}
} // namespace

void dependencyTests() {
    testAdjacentLibrary();
    testDependencies();
}
} // namespace e::tests
