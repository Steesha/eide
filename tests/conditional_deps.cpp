#include "dependencies.hpp"
#include "support.hpp"
#include "preprocessor.hpp"
#include <QCoreApplication>
#include <QTextStream>

using namespace e;

namespace {
Project program(const Str &declarations) {
    auto p = Project::create("条件依赖", false);
    p.add("源码", "源码/引用.ecc", (".版本 2\n" + declarations + "\n").toUtf8());
    return p;
}
void targets() {
    auto shared =
        program("#ifndef FEATURE\n#error 丢失目标宏\n#endif\n#ifndef 已启用\n#error 丢失工程宏\n#endif");
    shared.index["宏定义"] = Json{{"FEATURE", 1}, {"已启用", "1"}};
    const auto original = dump(shared.index);
    auto active = preprocess(shared, MacroTarget::host());
    require(!active.index.contains("宏定义") && dump(shared.index) == original,
            "单次预处理不能修改原工程宏定义");
    auto info = Dependencies::inspect(shared);
    require(info.nativeTargets() == allPlatforms() && info.legacyErrors.isEmpty() &&
                dump(shared.index) == original,
            "多目标检查必须使用同一份工程宏定义 " + info.summary());
    Dependencies::buildInputs(shared, "引用.ecc", MacroTarget::host(), true);
    require(dump(shared.index) == original &&
                !preprocess(shared, MacroTarget::legacy(), true).index.contains("宏定义"),
            "CMake 配置扫描和原格式输出保留原工程定义");
    auto plain = Dependencies::inspect(program(""));
    plain.check("Windows-arm64");
    plain.check("Linux-x64");
    plain.check("macos-x86_64");
    auto windows = Dependencies::inspect(program(".DLL命令 取值, 整数型, “示例.dll”, “value”"));
    require(windows.problems("Windows-arm64").isEmpty() && !windows.problems("Linux-x64").isEmpty(),
            "不含宏的工程也应按架构名查询系统依赖");
    auto conditional =
        Dependencies::inspect(program("#if defined(WIN64) && defined(ARM64)\n#error 暂不支持\n#endif"));
    conditional.check("win64");
    require(conditional.problems("windows-arm64").join(" ").contains("暂不支持"), "目标别名对应实际架构");
    auto arms = program("#ifdef WIN32\n.支持库 仅供旧版\n#elif defined(ARM64)\n#error 暂不支持\n#endif");
    auto legacy = Dependencies::inspectTarget(arms, MacroTarget::legacy());
    auto modern = Dependencies::inspectTarget(arms, MacroTarget::parse("win64"));
    auto unsupported = Dependencies::inspectTarget(arms, MacroTarget::parse("Linux-arm64"));
    require(legacy.items.last().name == "仅供旧版" && legacy.items.last().missing() &&
                modern.problems().isEmpty() && unsupported.preprocessingError.contains("暂不支持") &&
                unsupported.items.first().name == "krnln",
            "按所选目标定位依赖，保留预处理诊断和工程级依赖");
    auto repeated = Dependencies::inspect(program(R"ecc(.DLL命令 取数, 整数型, “示例.dll”, “value”
.DLL命令 取数, 整数型, “其他.dll”, “value”
.外部命令 取数, 整数型, “libdemo.so”, “value”, Linux)ecc"));
    require(repeated.problems("Windows").join(" ").contains("重复声明") &&
                repeated.problems("Linux").isEmpty() && repeated.nativeTargets() == QStringList{"Linux"},
            "同一平台的重复声明不应使其他平台也不可用");
}
void moduleVariants() {
    QTemporaryDir root;
    require(root.isValid(), "模块条件测试目录");
    auto module = Project::createModule("计算");
    const auto file = module.paths("源码").first();
    const auto path = root.filePath("计算/计算.eproj");
    const auto source =
        ".版本 2\n#如果定义 __ECC_NATIVE__\n.支持库 ePlatform\n" + legacyX86Guard +
        "\n.支持库 仅原生三十二位缺少\n#如果结束\n#否则\n.支持库 仅原版缺少\n#如果结束\n.程序集 计算\n";
    module.files[file] = source.toUtf8();
    bool split = false;
    require(onlyLegacyGuards(module, &split) && split, "可复用同一架构分支，原格式仍须单独扫描");
    module.write(path);
    auto client = program("");
    client.root = root.path();
    client.index["模块"] = List{"计算/计算.eproj"};
    for (const auto &selected : {MacroTarget::legacy(), MacroTarget::parse("win64"),
                                 MacroTarget::parse("linux-arm64"), MacroTarget::original()}) {
        auto report = Dependencies::inspect(client, selected);
        require(report.problems("win32").join(" ").contains("仅原生三十二位缺少") &&
                    report.problems("win64").isEmpty() && report.problems("linux-x86").isEmpty() &&
                    report.legacyErrors.join(" ").contains("仅原版缺少") &&
                    !report.legacyErrors.join(" ").contains("ePlatform"),
                "原格式与两类原生平台的子工程依赖必须分开");
    }
    module.files[file] = (source + "#ifdef ARM64\n.支持库 仅ARM缺少\n#endif\n").toUtf8();
    module.write(path, true);
    auto changed = Dependencies::inspect(client, MacroTarget::legacy());
    require(changed.problems("windows-arm64").join(" ").contains("仅ARM缺少") &&
                changed.problems("win64").isEmpty(),
            "子工程新增平台分支后必须重新逐个 CPU 解析");
    require(!onlyLegacyGuards(program("#ifdef __ECC_NATIVE__\n变量 ＝ PTR_BITS\n#endif"), &split),
            "即使只有原格式条件，普通代码中的目标宏也应触发完整扫描");
}
void conditionalLibraries() {
    auto p = program("#ifdef 带界面\n.支持库 例子\n#endif");
    auto path = Str("支持库/例子.elib");
    p.add("支持库", path, dump({{"名称", "例子"}, {"平台", "Windows"}, {"按源码引用", true}}));
    auto skipped = Dependencies::inspect(p);
    require(skipped.problems().isEmpty() && skipped.nativeTargets() == allPlatforms(),
            "未命中的库快照不应成为全局依赖");
    auto disabled = preprocess(p, MacroTarget::legacy(), true);
    Dependencies::materializeLibraries(disabled);
    disabled.validate();
    require(!disabled.files.contains(path) && p.files.contains(path),
            "导出副本只包含生效的支持库，源工程保留全部快照");
    p.index["宏定义"] = Json{{"带界面", "1"}};
    auto active = Dependencies::inspect(p);
    require(active.items.last().key == path && active.items.last().missing(), "启用分支沿用用户所存快照");
    auto selected = preprocess(p, MacroTarget::legacy(), true);
    Dependencies::materializeLibraries(selected);
    require(selected.files.contains(path) && selected.paths("支持库").size() == 2, "已选库不重复物化");
    p.index.remove("宏定义");
    p.files[path] = dump({{"名称", "例子"}, {"平台", "Windows"}});
    require(!Dependencies::inspect(p).problems().isEmpty(), "用户明确加入工程的库仍是全局依赖");
}
void shadowedNames() {
    const auto bar = Str(".支持库 ePlatform\n.程序集 程序\n.子程序 测试\n.局部变量 任务栏, ");
    for (auto type : {"平台任务栏", "ePlatform.平台任务栏"})
        require(Dependencies::inspect(program(bar + type)).nativeTargets() == QStringList{"Windows"},
                "任务栏构造函数需要 Windows，即使没有显式方法调用");
    require(Dependencies::inspect(program(bar + "平台任务栏\n.类 平台任务栏")).nativeTargets() ==
                allPlatforms(),
            "同名用户类型不引入 Windows 任务栏依赖");
    require(Dependencies::inspect(program(bar + "平台缩略图按钮")).nativeTargets() == allPlatforms(),
            "纯记录不需要任务栏接口");
    auto own = program(R"ecc(.支持库 shell
.常量 Windows系统目录, 3
.程序集 本地
.子程序 调用, 整数型
返回 (查询快捷方式 () ＋ #Windows系统目录)
.子程序 查询快捷方式, 整数型
返回 (1))ecc");
    require(Dependencies::inspect(own).nativeTargets() == allPlatforms(),
            "同名程序和常量优先于 Windows 限定的库成员");
    auto inherited = program(R"ecc(.支持库 shell
.类 子类, 父类
.子程序 读取, 整数型
返回 (查询快捷方式 ())
.类 父类
.子程序 查询快捷方式, 整数型
返回 (1))ecc");
    require(Dependencies::inspect(inherited).nativeTargets() == allPlatforms(), "子类调用同名基类方法");
    inherited.add("源码", "源码/调用.ecc",
                  ".程序集 调用\n.子程序 读取, 文本型\n返回 (查询快捷方式 (“例”))\n");
    require(Dependencies::inspect(inherited).nativeTargets() == QStringList{"Windows"},
            "其他类中同名方法不会隐藏真实支持库调用");
}
void supportRestrictions() {
    QTemporaryDir dir;
    require(dir.isValid(), "平台相关支持库测试目录");
    auto lib = Project::createSupport("平台文本");
    lib.files[lib.paths("源码").first()] = R"ecc(.版本 2
.常量 界面选项, 1, 公开
.程序集 示例
.子程序 共享, 整数型, 公开
返回 (0)
.子程序 平台方法, 整数型, 公开
返回 (1)
)ecc";
    lib.index["命令平台"] = Json{{"平台方法", List{"windows", "Linux"}}};
    lib.index["常量平台"] = Json{{"界面选项", "MACOS"}};
    lib.write(dir.filePath("库/平台文本.eproj"));
    auto p = Project::create("调用", false);
    p.root = dir.path();
    p.index["源码支持库"] = List{"库/平台文本.eproj"};
    auto &code = p.files[p.paths("源码").first()];
    auto probe = [&](const Bytes &body) {
        code = ".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n" + body + "\n";
        return Dependencies::inspect(p);
    };
    require(probe("返回 (共享 ())").nativeTargets() == allPlatforms(), "未使用的库命令不限制目标");
    auto named = probe("返回 (平台方法 ())");
    require(named.nativeTargets() == QStringList{"Windows", "Linux"} &&
                named.problems("macOS").join(" ").contains("平台方法 需要 Windows、Linux"),
            "仅引用的源码命令选择平台 " + named.summary());
    require(probe("返回 (#界面选项)").nativeTargets() == QStringList{"macOS"}, "公开常量限制");
    require(probe("返回 (平台方法 () ＋ #界面选项)").nativeTargets().isEmpty(), "命令与常量要求取交集");
    require(probe("#ifdef MACOS\n返回 (#界面选项)\n#else\n返回 (平台方法 ())\n#endif").nativeTargets() ==
                allPlatforms(),
            "平台专用调用可由条件编译隔开");
    require(probe("返回 (平台方法 ())\n.子程序 平台方法, 整数型\n返回 (2)").nativeTargets() ==
                allPlatforms(),
            "同名本地函数不限制平台");
    for (auto rules : List{Json{{"平台方法", List{}}}, Json{{"没有此方法", "Windows"}},
                           Json{{"平台方法", "WinXP"}}, List{1}}) {
        auto broken = lib;
        broken.index["命令平台"] = rules;
        bool rejected = false;
        try {
            sourceInterface(broken);
        } catch (const Error &e) {
            rejected = e.message.contains("命令平台");
        }
        require(rejected, "无效的平台声明不能静默放行");
    }
}
void rebaseModules() {
    QTemporaryDir folder;
    require(folder.isValid() && QDir().mkpath(folder.filePath("原处/模块")) &&
                QDir().mkpath(folder.filePath("原处/ecom")),
            "无法建立模块搜索目录");
    const auto first = folder.filePath("原处/模块/计算.ec"), second = folder.filePath("原处/ecom/辅助.ec");
    saveFile(first, encodeLegacy(Project::createModule("计算"), {}));
    saveFile(second, encodeLegacy(Project::createModule("辅助"), {}));
    auto p = program("");
    p.root = folder.filePath("原处");
    p.index["模块"] = List{"计算.ec", Json{{"路径", "$辅助.ec"}, {"原路径", "D:\\历史\\辅助.ec"}}};
    p.index["依赖位置"] = Json{{"别名.ec", "模块/计算.ec"}};
    require(Dependencies::inspect(p).problems().isEmpty(), "移动前从默认模块目录解析依赖");
    auto original = dump(p.index);
    auto moved = p;
    Dependencies::rebase(moved, folder.filePath("另存"));
    auto dest = folder.filePath("另存/例子.eproj");
    moved.write(dest);
    auto restored = Project::read(dest);
    auto refs = restored.index.value("模块").toArray();
    auto report = Dependencies::inspect(restored);
    auto overridePath = restored.index.value("依赖位置").toObject()["别名.ec"].toString();
    require(report.problems().isEmpty() && report.modules.size() == 2 &&
                report.modules[0].path == QFileInfo(first).canonicalFilePath() &&
                report.modules[1].path == QFileInfo(second).canonicalFilePath() &&
                QDir::isRelativePath(refs[0].toObject()["路径"].toString()) &&
                refs[1].toObject()["原路径"] == "D:\\历史\\辅助.ec" && dump(p.index) == original &&
                QFileInfo(QDir(restored.root).absoluteFilePath(overridePath)).canonicalFilePath() ==
                    QFileInfo(first).canonicalFilePath(),
            "另存后保留搜索目录里的模块、间接引用和原始导出路径 " + report.summary());
}
void locateLibrary() {
    // The optional SDK path is read as metadata only. No FNE is executed.
    auto file = Str("installed/e/lib/BmpOperate.fne");
    if (!QFileInfo(file).isFile())
        return;
    auto plain = program(".支持库 BmpOperate");
    auto before = Dependencies::inspect(plain);
    before.locate(plain, before.items.size() - 1, file);
    plain.files["源码/引用.ecc"] = ".版本 2\n#ifdef WIN32\n.支持库 BmpOperate\n#endif\n";
    require(Dependencies::inspect(plain).nativeTargets() == allPlatforms() &&
                Dependencies::inspectTarget(plain, MacroTarget::legacy()).items.last().name == "BmpOperate",
            "无宏时定位的支持库也必须随之后新增的条件分支启停");
    auto explicitRef = program("");
    Dependencies::addLibrary(explicitRef, file);
    require(!json(explicitRef.files.value(explicitRef.paths("支持库").last()))["按源码引用"].toBool() &&
                Dependencies::inspect(explicitRef).items.last().name == "BmpOperate" &&
                Dependencies::inspect(explicitRef).nativeTargets() == allPlatforms(),
            "显式添加的原生位图库不依赖源码声明，且不应收窄编译平台");
    auto p = program("#ifdef 界面\n.支持库 BmpOperate.fne\n#endif");
    p.root = QDir::currentPath();
    p.index["宏定义"] = Json{{"界面", 1}};
    auto deps = Dependencies::inspect(p);
    int i = deps.items.size() - 1;
    require(i > 0 && deps.items[i].name == "BmpOperate" && deps.items[i].key.isEmpty(),
            "从已启用的源码分支定位 SDK");
    deps.locate(p, i, file);
    auto path = p.paths("支持库").last();
    auto ref = json(p.files.value(path));
    require(ref["按源码引用"].toBool() && !ref["标识"].toString().isEmpty() &&
                !ref["引用"].toObject().isEmpty() && QDir::isRelativePath(ref["路径"].toString()),
            "保存按源码生效的相对路径、标识和命令快照");
    p.index.remove("宏定义");
    require(Dependencies::inspect(p).nativeTargets() == allPlatforms(),
            "定位后关闭对应分支不再限制其他平台");
    auto normal = Dependencies::buildInputs(p, "引用.ecc", MacroTarget::host(), false);
    auto scanned = Dependencies::buildInputs(p, "引用.ecc", MacroTarget::host(), true);
    auto sdk = QFileInfo(file).canonicalFilePath();
    require(!normal.contains(sdk) && scanned.contains(sdk),
            "CMake 配置扫描保留暂未启用的明文库，实际编译按当前目标选择");
    auto previous = p.files;
    auto old = decodeLegacy(encodeLegacy(p, {}), {});
    require(old.paths("支持库").size() == 1 && p.files == previous, "原格式排除已停用的源码依赖");
    p.index["宏定义"] = Json{{"界面", 1}};
    require(Dependencies::inspect(p).problems().isEmpty(), "重新启用对应分支可直接使用已定位的文件");
    for (const auto &kind : QStringList{"程序", "易模块"}) {
        p.index["类型"] = kind;
        if (kind == "易模块")
            p.files[p.paths("源码").first()] =
                ".版本 2\n.程序集 编程\n.子程序 入口, 整数型, 公开\n返回 (1)\n";
        auto bytes = encodeLegacy(p, libraryPath());
        auto restored = decodeLegacy(bytes, libraryPath());
        require(restored.index["类型"] == kind && restored.paths("支持库").size() == 2 &&
                    !json(restored.files.value(restored.paths("支持库").last())).contains("按源码引用") &&
                    encodeLegacy(restored, libraryPath()) == bytes,
                "已定位的支持库在 .e 和 .ec 中保留原始编号与接口");
    }
}
void rebaseLibraries() {
    const Str file = "installed/e/lib/BmpOperate.fne";
    if (!QFileInfo(file).isFile())
        return;
    QTemporaryDir folder;
    require(folder.isValid() && QDir().mkpath(folder.filePath("原处/支持库")) &&
                QDir().mkpath(folder.filePath("原处/lib")),
            "无法建立本地库搜索目录");
    auto single = folder.filePath("原处/例子.ecc");
    saveFile(single, ".版本 2\n#ifdef WIN32\n#define 指定库 本地示例\n.支持库 指定库\n#endif\n"
                     ".程序集 例子\n.子程序 _启动子程序, 整数型\n返回 (0)\n");
    for (bool saved : {false, true}) {
        auto p = e::open(single);
        auto local = folder.filePath(saved ? "原处/lib/本地示例.fne" : "原处/支持库/本地示例.fne");
        saveFile(local, readFile(file));
        if (saved)
            p.add("支持库", "支持库/本地示例.elib", dump({{"名称", "本地示例"}, {"按源码引用", true}}));
        auto before = Dependencies::inspectTarget(p, MacroTarget::legacy());
        require(before.items.last().path == QFileInfo(local).canonicalFilePath(),
                "移动前解析条件分支中的宏库名 " + before.summary());
        auto dest = folder.filePath(saved ? "查找已有库" : "自动定位");
        Dependencies::rebase(p, dest);
        p.write(dest + "/例子.eproj");
        auto restored = Project::read(dest + "/例子.eproj");
        auto report = Dependencies::inspectTarget(restored, MacroTarget::legacy());
        auto lib = report.items.last();
        require(!lib.missing() && lib.path == QFileInfo(local).canonicalFilePath() &&
                    !lib.requested.isEmpty() && QDir::isRelativePath(lib.requested) &&
                    restored.files.value("例子.ecc") == readFile(single) &&
                    Dependencies::inspect(restored).nativeTargets() == allPlatforms(),
                "另存后只在相应分支使用原工程目录自动定位的支持库 " + report.summary());
        auto legacy = encodeLegacy(restored, {});
        auto old = decodeLegacy(legacy, {});
        require(old.paths("支持库").size() == 2 && encodeLegacy(old, {}) == legacy,
                "单文件另存后导出保留条件选中的库");
        require(QFile::remove(local), "无法清理测试库");
    }
    auto global = program(".支持库 BmpOperate");
    global.root = folder.filePath("原处");
    auto files = global.files;
    Dependencies::rebase(global, folder.filePath("同一全局搜索路径"));
    require(global.files == files, "新根仍能命中同一库时无需固化 SDK 路径");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        targets();
        moduleVariants();
        conditionalLibraries();
        shadowedNames();
        supportRestrictions();
        rebaseModules();
        locateLibrary();
        rebaseLibraries();
        QTextStream(stdout) << Str("多架构依赖与条件支持库定位通过") << Qt::endl;
        return 0;
    } catch (const Error &error) {
        QTextStream(stderr) << error.message << Qt::endl;
        return 1;
    }
}
