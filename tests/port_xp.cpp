#include "port_test.hpp"

namespace e::test {
void xpTests() {
    auto api = nativeLibrary("xplib");
    require(!api.sourceProject.isEmpty() && api.commands == QStringList{"XP风格"} &&
                api.constants == QStringList{"无风格", "蓝色风格", "绿色风格", "银色风格"},
            "XP 风格源码支持库接口");
    const Str file = "installed/e/lib/xplib.fne";
    if (QFileInfo::exists(file)) {
        const auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.commands == sdk.commands && api.constants == sdk.constants &&
                    api.signatures[0].english == sdk.signatures.value(0).english &&
                    api.signatures[0].args == sdk.signatures.value(0).args &&
                    api.signatures[0].result == sdk.signatures.value(0).result,
                "XP 风格原版命令和常量编号");
    }
    auto p = Project::create("xplib");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] =
        List{Json{{"名称", "按钮1"}, {"类型", "按钮"}, {"标题", "确定"}, {"宽度", 90}, {"高度", 26}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 xplib
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
调试输出 (#无风格, #蓝色风格, #绿色风格, #银色风格)
调试输出 (XP风格 (#无风格), XP风格 (#蓝色风格), XP风格 (#绿色风格), XP风格 (#银色风格))
调试输出 (XP风格 (4), XP风格 (-1), XP风格 (#无风格), 按钮1.标题)
结束 ()
)ecc";
    expectProject(p, "0 1 2 3\n真 真 真 真\n假 假 真 确定\n");
}
} // namespace e::test
