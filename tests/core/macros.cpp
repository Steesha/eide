#include "fixtures.hpp"
#include "suite.hpp"
#include "syntax.hpp"

namespace e::tests {
void macroTests() {
    auto win32 = MacroTarget::legacy();
    auto nativeSource = console(R"ecc(
#ifdef __ECC_NATIVE__
返回 (32)
#elif __ECC_LEGACY__
返回 (5)
#else
#error 未设置输出格式
#endif
)ecc");
    auto legacy = decodeLegacy(encodeLegacy(nativeSource, {}), {});
    test(compile(nativeSource, Output::IR, false, win32).contains("ret i32 32") &&
             compile(legacy, Output::IR, false, win32).contains("ret i32 5"),
         "原生 Windows x86 和 .e/.ec 还原分支必须可以分别实现");
    auto win64 = MacroTarget::parse("win64");
    auto arm = MacroTarget::parse("windows-arm64");
    auto mac = MacroTarget::parse("macos-arm64");
    auto linux64 = MacroTarget::parse("linux-x64");
    auto tokens = Lexer("  ＃如果定义 WIN64\n#换行符\n# endif").all();
    test(tokens[1].kind == TokenKind::Preprocessor && tokens[1].spelling == "#ifdef" &&
             tokens[5].kind == TokenKind::Hash && tokens[8].spelling == "#endif",
         "识别宏指令，保留常量标记");
    auto program = console(R"ecc(#定义 求积(a, b) ((a) * (b))
#define 双倍(x) 求积(x, 2)
#define 取值 9
#如果定义 WINDOWS
#if defined(_WIN64) && !defined(WIN32) && defined(_WIN32)
#ifdef ARM64
#define 平台 “Windows ARM64”
#else
#define 平台 “Windows x64”
#endif
#否则如果 WIN32 && 已定义(_WIN32) 且 !defined(_WIN64) && !WIN64
#define 平台 “原版 x86”
#else
#error 无效的架构
#endif
#elif defined(MACOS) && (PTR_BITS == 64)
#define 平台 “Mac”
#elif LINUX
#define 平台 “Linux”
#否则
#define 平台 “其他”
#如果结束
#if 0
.未定义的语句 (
#ifdef 不生效
#error 不生效
#endif
.支持库 无此库
.外部命令 错误, , , , 错误平台
#endif
#如果未定义 未指定
调试输出 (平台, 双倍(取值 + 1))
#如果结束
返回 (0))ecc");
    auto original = program.files;
    auto src = program.paths("源码").first();
    auto active = [&](const MacroTarget &t) {
        return utf8(preprocess(program, t).files[src]);
    };
    test(active(win32).contains("“原版 x86”") && active(win64).contains("“Windows x64”") &&
             active(arm).contains("“Windows ARM64”") && active(mac).contains("“Mac”") &&
             active(linux64).contains("“Linux”"),
         "平台、位数和指令集的条件分支");
    test(!active(mac).contains("未定义的语句") && active(win32).count('\n') == original[src].count('\n'),
         "剔除无效分支且保持行号");
    auto deps = Dependencies::inspect(program);
    test(deps.nativeTargets() == allPlatforms() && deps.problems().isEmpty() && deps.legacyErrors.isEmpty(),
         "跳过不生效的依赖与语法 " + deps.summary());
    test(run(program).endsWith(" 20\n"), "函数宏展开后经 LLVM 运行");
    auto binary = encodeLegacy(program, {});
    auto old = decodeLegacy(binary, {});
    test(run(old) == "原版 x86 20\n" && encodeLegacy(old, {}) == binary && original == program.files,
         "Windows 32 位导出、未改写源代码、原件重新导出");
    auto expand = [&](Str text) {
        return expandSource(text, "宏.ecc", {}, mac, true).text;
    };
    test(expand("#define 色 11\n色 + #色 + “色” + \"色\" + 颜色 ' 色\n#undef 色\n色") ==
             "11 + #色 + “色” + \"色\" + 颜色 ' 色\n色",
         "不改写字符串、注释、常量和其他名字");
    test(expand("#define F(a, b) b + a\nF(命令 (1, 2), {3, 4})") == "{3, 4} + 命令 (1, 2)",
         "宏参数内的逗号");
    test(expand("#if (0 && (1/0)) || ((1 << 4) + 3 * 2 == 0x16 && (5 & 1))\n通过\n#endif") == "通过",
         "条件表达式优先级、位运算和短路");
    test(expand("#if 1\n甲\n#elif 2/0\n乙\n#endif") == "甲", "已命中分支不再计算后续条件");
    reject([&] { expand("#ifdef A\n#if 1\n#endif"); }, "宏.ecc:1");
    reject([&] { expand("#else"); }, "缺少匹配");
    reject([&] { expand("#ifdef A\n#else\n#else\n#endif"); }, "#else 后");
    reject([&] { expand("#if 1/0"); }, "除数为零");
    reject([&] { expand("#DEFINE A B\n#define B A\nA"); }, "递归宏");
    reject([&] { expand("#define F(a,b) a\nF (1)"); }, "需要 2 个参数");
    reject([&] { expand("#define WIN32 1"); }, "内置宏");
    reject([&] { expand("#error 应当中止"); }, "应当中止");
    auto bad = console("#if 0\n跳过 ()\n#endif\n返回 (没有的变量)");
    reject([&] { compile(bad, Output::Check); }, "程序集1.ecc:7");
    auto badExport = console("#if 0\n跳过 ()\n#else\n.作用域结束\n#endif\n返回 (0)");
    reject([&] { encodeLegacy(badExport, {}); }, "程序集1.ecc:7");
    auto features = console("#ifdef 特性\n调试输出 (特性)\n#endif\n返回 (0)");
    Json definitions;
    defineMacro(definitions, "特性=17");
    features.index["宏定义"] = definitions;
    test(run(features) == "17\n", "工程定义适用于编译");
    auto external =
        console("返回 (0)\n#ifdef WINDOWS\n.DLL命令 示例, 整数型, \"sample.dll\", \"Test\"\n#else\n"
                ".外部命令 示例, 整数型, \"libsample.so\", \"Test\", Linux\n#endif");
    auto metadata = Dependencies::inspect(external);
    test(metadata.legacyErrors.isEmpty() && metadata.nativeTargets().contains("Windows") &&
             metadata.nativeTargets().contains("Linux") && !metadata.nativeTargets().contains("macOS"),
         "各平台独立计算依赖，原格式只检查 Windows 声明 " + metadata.summary());
    test(metadata.problems("Windows").isEmpty() && metadata.problems("Linux").isEmpty() &&
             !metadata.problems("macOS").isEmpty() && metadata.problems("Windows-arm64").isEmpty(),
         "非本机的依赖诊断使用各自目标的展开结果");
    auto selected = console(
        "#if defined(WIN32)\n返回 (10)\n#elif defined(LINUX) && defined(ARM64)\n返回 (20)\n#else\n#error 此目标未实现\n#endif");
    auto filtered = Dependencies::inspect(selected);
    const auto singleTarget = Dependencies::inspectTarget(selected, win64);
    test(singleTarget.problems().isEmpty(), "宏错误不应要求重新定位支持库");
    reject([&] { singleTarget.check(win64.name()); }, "此目标未实现");
    test(filtered.legacyErrors.isEmpty() && filtered.problems("Linux-arm64").isEmpty() &&
             filtered.problems("Linux-x86_64").join(" ").contains("此目标未实现") &&
             filtered.problems("win64").join(" ").contains("此目标未实现") &&
             filtered.problems("win32").isEmpty() && filtered.summary().contains("Linux-arm64"),
         "某个目标的 #error 不影响其它平台或原格式导出");
    auto dll = console("#ifdef WIN32\n返回 (取值 (PTR_BITS))\n#else\n返回 (64)\n#endif\n"
                       ".DLL命令 取值, 整数型, “测试.dll”, “read”\n.参数 长度, 整数型");
    const auto winIR = compile(dll, Output::IR, false, win32);
    test(winIR.contains("i686-pc-windows-msvc") && winIR.contains("x86_stdcallcc") &&
             winIR.contains("(i32 32)"),
         "Win32 分支、指针宽度与 DLL stdcall 必须按目标而非宿主决定");
    test(compile(selected, Output::Object, false, win32).left(2).toHex() == "4c01" &&
             compile(dll, Output::Object, false, win64).left(2).toHex() == "6486",
         "LLVM 交叉编译应生成 i386、AMD64 两种 Windows COFF 对象");
    reject([&] { compile(selected, Output::Check, false, win64); }, "此目标未实现");
    auto converted = decodeLegacy(encodeLegacy(external, {}), {});
    test(Source::parse(converted).declarations.first().directive == "DLL命令",
         "原格式只写入 Windows DLL 声明");
}
} // namespace e::tests
