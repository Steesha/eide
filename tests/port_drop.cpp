#include "port_test.hpp"

namespace e::test {
void dropTests() {
    const auto api = nativeLibrary("edroptarget");
    require(api.sourceOwners.size() == 2 && api.nativeComponents.contains(1) &&
                api.events.value(1).size() == 4 && nativeWidgets().contains("拖放对象"),
            "拖放对象的源码成员、事件与工具箱");
    const Str file = "installed/e/lib/edroptarget.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.guid == sdk.guid && api.commands == sdk.commands && api.types == sdk.types &&
                    api.props == sdk.props && api.propTypes == sdk.propTypes &&
                    api.memberEnglish == sdk.memberEnglish && api.events == sdk.events &&
                    api.members == sdk.members,
                "拖放接口与原版 SDK 一致");
        for (int n : {0, 1}) {
            auto a = api.signatures.value(n), b = sdk.signatures.value(n);
            require(a.args == b.args && a.result == b.result && a.english == b.english,
                    "拖放原版方法 " + api.commands.at(n));
        }
        for (auto &name : api.events[1])
            require(api.eventSignature(1, name).args == sdk.eventSignature(1, name).args,
                    "拖放事件参数 " + name);
    }
    auto p = Project::create("拖放");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] =
        List{Json{{"名称", "拖放对象1"}, {"类型", "拖放对象"}, {"可视", false}, {"宽度", 26}, {"高度", 26}},
             Json{{"名称", "拖放对象2"},
                  {"类型", "拖放对象"},
                  {"可视", false},
                  {"接收文本", true},
                  {"接收URL", true}},
             Json{{"名称", "编辑框1"}, {"类型", "编辑框"}, {"宽度", 80}, {"高度", 28}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 edroptarget
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 编号, 整数型
编号 ＝ 取窗口句柄 ()
调试输出 (拖放对象1.接收文件, 拖放对象1.接收文本, 拖放对象1.接收URL, 拖放对象1.接收超文本)
调试输出 (拖放对象2.接收文本, 拖放对象2.接收URL, 拖放对象2.接收超文本, 拖放对象2.接收文件)
拖放对象1.接收文本 ＝ 真
拖放对象1.接收URL ＝ 真
拖放对象1.接收文件 ＝ 真
调试输出 (拖放对象1.接收文件, 拖放对象1.接收文本, 拖放对象1.接收URL, 拖放对象1.接收超文本)
调试输出 (拖放对象1.注册拖放控件 (编号), 拖放对象1.注册拖放控件 (编号), 拖放对象2.注册拖放控件 (编号))
拖放对象1.撤消拖放控件 (编号)
调试输出 (拖放对象2.注册拖放控件 (编号), 拖放对象1.注册拖放控件 (0), 拖放对象1.注册拖放控件 (编辑框1.取窗口句柄 ()))
结束 ()
.子程序 _拖放对象1_得到文本
.参数 文本, 文本型
编辑框1.内容 ＝ 文本
)ecc";
    expectProject(p, "假 假 假 假\n真 真 假 假\n真 真 真 假\n真 假 假\n真 假 真\n");
}
} // namespace e::test
