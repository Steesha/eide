#include "cli/driver.hpp"
#include <QCoreApplication>
#include <cstdio>

using namespace e;
using namespace e::cli;

namespace {
void reject(const QStringList &args, const Str &reason) {
    try {
        parseOptions(args);
    } catch (const Error &error) {
        require(error.message.contains(reason), "参数错误提示不匹配 " + error.message);
        return;
    }
    fail("未拒绝参数 " + args.join(" "));
}

void targets() {
    auto module = Project::createModule("测试");
    module.index["编译目标"] = "win32";
    auto selected = [&](const QStringList &args) {
        auto opt = parseOptions(args);
        auto copy = module;
        opt.applyTo(copy);
        return opt.target;
    };
    require(selected({"check", "测试.eproj"}).originalFormat, "默认检查应与模块发布格式一致");
    require(!selected({"check", "测试.eproj", "--keep-going"}).originalFormat, "汇总检查使用 LLVM");
    for (const QStringList &args : {QStringList{"check", "--target", "win32", "测试.eproj"},
                                    QStringList{"check", "测试.eproj", "--target=win32"},
                                    QStringList{"object", "测试.eproj", "测试.obj"}}) {
        auto target = selected(args);
        require(target.isWindowsX86() && !target.originalFormat, "显式原生目标不得切换到 .ec");
    }
    require(selected({"build", "测试.eproj", "发布.ec"}).originalFormat, "模块输出格式");
    require(selected({"build", "测试.eproj", "程序.exe", "--target=win64"}).bits() == 64,
            "命令行目标应覆盖工程目标");
    require(!MacroTarget::legacy().artifactTarget(Project::create("测试")).originalFormat,
            "普通 x86 工程应编译为原生程序");
    reject({"object", "测试.eproj", "-o", "测试.obj", "--target", "legacy"}, "原生代码");
    reject({"build", "测试.eproj", "发布.ec", "--target", "win64"}, "Windows x86");
    reject({"check", "--target=win32", "测试.eproj", "--target=win64"}, "重复指定");
}

void arguments() {
    auto request = parseOptions({"run", "问候.eproj", "-D测试=1", "--", "--target", "win32", "带 空格"});
    require(request.arguments == QStringList{"--target", "win32", "带 空格"} && !request.targetSet,
            "程序参数不应被编译器消耗");
    auto project = Project::create("问候", false);
    request.applyTo(project);
    require(project.index["宏定义"].toObject().contains("测试"), "按本次调用追加宏");
    auto forwarded = parseOptions({"run", "问候.eproj", "甲", "-D乙=2"});
    require(forwarded.definitions.isEmpty() && forwarded.arguments == QStringList{"甲", "-D乙=2"},
            "首个程序参数结束选项解析");
    auto object = parseOptions({"object", "测试.eproj", "-o", "文件.obj", "--module", "依赖.eproj",
                                "--support", "库.eproj", "--module-test"});
    require(object.modules == QStringList{"依赖.eproj"} && object.supports == QStringList{"库.eproj"} &&
                object.dest == "文件.obj" && object.moduleTest,
            "模块和支持库参数应互相独立");
    reject({"new", "示例.eproj", "--module", "--console"}, "只能选择");
    reject({"library", "示例.fne", "--json", "--types"}, "仅使用");
}

void driver() {
    Str output, errors;
    QTextStream out(&output), err(&errors);
    Driver cli(out, err);
    require(cli.run({"--help"}) == 0 && !output.contains("ecc mcp"), "引导工具不提供 MCP");
    Driver client(out, err, [](const QStringList &args) { return args == QStringList{"--help"} ? 17 : 1; });
    require(client.run({"mcp", "--help"}) == 17, "MCP 独立处理参数和返回码");
    require(client.run({"help", "mcp"}) == 17, "通用帮助可进入 MCP 注册说明");
    require(client.run({"check"}) == 1 && errors.contains("输入文件"), "参数错误写入错误流");
    require(cli.run({"macro-typo"}) == 2, "未知命令返回用法错误");
}

void help() {
    auto read = [](const QStringList &args) {
        Str output, errors;
        QTextStream out(&output), err(&errors);
        Driver cli(out, err);
        require(cli.run(args) == 0 && errors.isEmpty(), "帮助命令不应读取工程 " + args.join(" "));
        return output;
    };
    const auto index = read({"--help"});
    require(index == read({"help"}), "两种帮助入口应该显示同一份命令表");
    for (const auto &line : index.split('\n')) {
        if (!line.startsWith("  ecc "))
            continue;
        const auto name = line.simplified().section(' ', 1, 1);
        const auto details = read({"help", name});
        require(details.startsWith("ecc " + name + " ") && details == read({name, "--help"}),
                "命令表的每个命令均应有独立帮助 " + name);
    }
    require(read({"deps", "-h"}) == read({"targets", "-h"}), "别名与主命令的用法一致");
    const auto check = read({"check", "-h"});
    require(check.contains("--module") && check.contains("--target win32") &&
                check.contains("--keep-going"),
            "检查命令说明模块和原生目标");
    require(!read({"export", "-h"}).contains("--target"), "不提示无法用于导出的跨平台选项");
    require(parseOptions({"run", "测试.eproj", "--help"}).arguments == QStringList{"--help"},
            "工程之后的帮助选项属于被运行程序");
}
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        targets();
        arguments();
        driver();
        help();
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
