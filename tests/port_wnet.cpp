#include "port_test.hpp"
#include "dependencies.hpp"

namespace e::test {
void wnetTests() {
    auto lib = nativeLibrary("WNet");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 1 && lib.nativeSymbols.size() == 4 &&
                lib.unavailableCommands.size() == 9 && lib.extensionCommands.size() == 1,
            "本地盘符查询接口");
    const Str file = "installed/e/lib/WNet.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.enums == sdk.enums &&
                    lib.enumOrder == sdk.enumOrder && lib.props[1] == sdk.props[1] &&
                    lib.propTypes[1] == sdk.propTypes[1],
                "WNet 原版类型、枚举和英文名");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            require(lib.members[1].contains(i) && lib.commands[i] == sdk.commands[i] && a.args == b.args &&
                        a.result == b.result && a.english == b.english && a.defaults == b.defaults,
                    "WNet SDK 签名 " + Str::number(i) + " " + sdk.commands[i]);
        }
    }
    auto windows = Project::create("盘符路径", false);
    auto &program = windows.files[windows.paths("源码").first()];
    program = R"ecc(.版本 2
.支持库 WNet
.程序集 盘符测试
.子程序 _启动子程序, 整数型
.局部变量 路径, WNet.局域网操作
.局部变量 文本, 文本型
路径.取对应资源 (“1:”)
路径.取资源路径 (“1:”, 文本, , )
返回 (0)
)ecc";
    auto info = Dependencies::inspect(windows);
    require(info.nativeTargets() == QStringList{"Windows"} && info.problems("Windows-x64").isEmpty() &&
                info.problems("Linux").join(" ").contains("局域网操作.取对应资源") &&
                info.problems("macOS").join(" ").contains("局域网操作.取资源路径"),
            "查询本机映射只有 Windows 目标 " + info.summary());
    program.replace("WNet.局域网操作", "局域网操作");
    auto legacy = encodeLegacy(windows, {});
    auto restored = decodeLegacy(legacy, {});
    require(Dependencies::inspect(restored).nativeTargets() == QStringList{"Windows"} &&
                encodeLegacy(restored, {}) == legacy,
            "盘符方法允许原格式互转");
    program.replace("路径.取对应资源", "#ifdef WINDOWS\n路径.取对应资源");
    program.replace("返回 (0)", "#endif\n返回 (0)");
    require(Dependencies::inspect(windows).nativeTargets() == allPlatforms(), "停用的盘符命令不应限制平台");
    // No syntactically valid drive is sent to Windows, even for a read.
#ifdef Q_OS_WIN
    expectRun("WNet", R"ecc(
.局部变量 甲, 局域网操作
.局部变量 乙, 局域网操作
.局部变量 完整, 文本型
.局部变量 连接, 文本型
.局部变量 相对, 文本型
完整 ＝ “甲”
连接 ＝ “乙”
相对 ＝ “丙”
调试输出 (甲.取对应资源 (“1:”) ＝ “”, 甲.取错误信息 () ≠ “”, 乙.取错误信息 () ＝ “”)
调试输出 (甲.取对应资源 (“”) ＝ “”, 甲.取对应资源 (“word:”) ＝ “”, 甲.取对应资源 (“A:\”) ＝ “”)
调试输出 (甲.取资源路径 (“相对\路径”, 完整, , ), 甲.取资源路径 (“\\合成\资源”, 完整, 连接, 相对))
调试输出 (甲.取资源路径 (“?:\目录”, 完整, , ), 甲.取资源路径 (“1:\文件”, 完整, 连接, ))
调试输出 (完整, 连接, 相对, 甲.取错误信息 () ≠ “”)
调试输出 (#资源类型.全部, #资源类型.共享文件夹, #资源类型.共享打印机)
返回 (0)
)ecc",
              "真 真 真\n真 真 真\n假 假\n假 假\n甲 乙 丙 真\n0 1 2\n");
#else
    bool limited = false;
    try {
        compile(restored, Output::Check);
    } catch (const Error &err) {
        limited = err.message.contains("Windows") && err.message.contains("取资源路径");
    }
    require(limited, "非 Windows 编译应提示盘符命令的平台限制");
#endif
    auto p = Project::create("拆分路径", false);
    auto &source = p.files[p.paths("源码").first()];
    // GBK 81 40 / 81 5C contain byte values for @ / backslash. Neither
    // byte is a delimiter when it occurs within a Chinese character.
    source = R"ecc(.版本 2
.支持库 WNet
.程序集 本地
.子程序 _启动子程序, 整数型
.局部变量 拆分, 局域网操作
.局部变量 名称, 文本型
.局部变量 后缀, 文本型
调试输出 (拆分.拆分资源路径 (“\\主机\共享\文 件.txt”, 名称, 后缀), 名称, 后缀)
调试输出 (拆分.拆分资源路径 (“//丂/乗/一/二/”, 名称, 后缀), 名称, 后缀)
调试输出 (拆分.拆分资源路径 (“\\合成\示例”, 名称, 后缀), 名称, 后缀 ＝ “”)
调试输出 (拆分.拆分资源路径 (“\\合成\示例\”, 名称, 后缀), 后缀 ＝ “\”)
调试输出 (拆分.拆分资源路径 (“\\合成”, 名称, 后缀), 拆分.拆分资源路径 (“\\合成\”, 名称, 后缀), 拆分.拆分资源路径 (“\\.\示例”, 名称, 后缀))
调试输出 (拆分.拆分资源路径 (“\\合成\示例\..\甲”, 名称, 后缀), 拆分.拆分资源路径 (“\\合成\\甲”, 名称, 后缀), 拆分.拆分资源路径 (“\\?\示例”, 名称, 后缀))
调试输出 (名称, 后缀, 拆分.取错误信息 () ≠ “”)
调试输出 (拆分.拆分资源路径 (“\\合成\资料\甲”, 名称, ), 名称, 拆分.取错误信息 () ＝ “”)
返回 (0)
)ecc";
    require(Dependencies::inspect(p).nativeTargets() == allPlatforms(), "UNC 文本拆分跨平台");
    expectNative(p, "真 \\\\主机\\共享 \\文 件.txt\n真 \\\\丂\\乗 \\一\\二\\\n真 \\\\合成\\示例 真\n真 真\n"
                    "假 假 假\n假 假 假\n\\\\合成\\示例 \\ 真\n真 \\\\合成\\资料 真\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        rejected = err.message.contains("扩展命令");
    }
    require(rejected, "拆分路径扩展不可导出至旧格式");
}
} // namespace e::test
