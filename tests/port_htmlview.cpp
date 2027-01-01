#include "port_test.hpp"

namespace e::test {
void htmlviewTests() {
    auto api = nativeLibrary("HtmlView");
    require(api.widgetTypes.contains(1) && api.signatures.size() == 8 && api.events.value(1).size() == 10 &&
                api.unavailableCommands.keys() == QList<int>{11, 12},
            "超文本浏览框公开接口");
    const Str sdkPath = "installed/e/lib/HtmlView.fne";
    if (QFileInfo::exists(sdkPath)) {
        auto sdk = Library::fromFile(sdkPath);
        require(api.guid == sdk.guid && api.types == sdk.types && api.typeEnglish == sdk.typeEnglish &&
                    api.props == sdk.props && api.propTypes == sdk.propTypes &&
                    api.memberEnglish == sdk.memberEnglish && api.events == sdk.events &&
                    api.constants == sdk.constants && api.constantValues == sdk.constantValues,
                "超文本浏览框属性、事件、常量编号或别名");
        for (auto name : sdk.events[1]) {
            auto a = api.eventSignatures[1].value(name), b = sdk.eventSignatures[1].value(name);
            require(a.result == b.result && a.args == b.args, "超文本浏览框事件参数 " + name);
        }
        for (int op : {0, 1, 2, 3, 4, 8, 11, 12}) {
            auto a = api.signatures.value(op), b = sdk.signatures.value(op);
            require(api.commands.value(op) == sdk.commands.value(op) && a.result == b.result &&
                        a.english == b.english && a.args == b.args && a.defaults == b.defaults,
                    "超文本浏览框命令原型 " + sdk.commands.value(op));
        }
    }
    auto p = Project::create("HtmlView");
    const auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "网页1"},
                             {"类型", "超文本浏览框"},
                             {"左边", 8},
                             {"顶边", 8},
                             {"宽度", 320},
                             {"高度", 200}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 HtmlView
.程序集 窗口程序集1
.程序集变量 载入次数, 整数型
.程序集变量 完成次数, 整数型
.程序集变量 跳转次数, 整数型
.程序集变量 就绪次数, 整数型
.程序集变量 当前进度, 整数型
.程序集变量 标题次数, 整数型
.程序集变量 状态次数, 整数型
.程序集变量 新窗口数, 整数型
.程序集变量 允许后退, 逻辑型
.子程序 __启动窗口_创建完毕
调试输出 (网页1.字体大小, 网页1.离线浏览, 网页1.静默, 网页1.地址 ＝ “”, 网页1.允许设计时预览)
网页1.字体大小 ＝ 4
网页1.离线浏览 ＝ 真
网页1.静默 ＝ 真
网页1.允许设计时预览 ＝ 真
调试输出 (网页1.字体大小, 网页1.离线浏览, 网页1.静默, 网页1.允许设计时预览)
写到文件 (“第一页.html”, 到字节集 (“<html><head><title>第一页</title></head><body>正文</body></html>”))
写到文件 (“第二页.html”, 到字节集 (“<html><head><title>第二页</title></head><body>正文</body></html>”))
网页1.跳转 (“第一页.html”)
调试输出 (网页1.标题, 网页1.地址, 网页1.取文档类型 (), 网页1.是否正在下载 (), 网页1.是否就绪 ())
网页1.地址 ＝ “第二页.html”
网页1.跳转 (“取消.html”)
网页1.跳转 (“第一页.html”, , “独立窗口”)
调试输出 (网页1.标题, 网页1.地址, 允许后退, 新窗口数)
网页1.执行命令 (#后退)
调试输出 (网页1.标题, 允许后退)
网页1.执行命令 (#前进)
调试输出 (网页1.标题, 允许后退)
网页1.执行命令 (#刷新)
网页1.执行命令 (#到首页)
调试输出 (网页1.标题, 网页1.状态条文本, 当前进度, 载入次数, 完成次数, 跳转次数, 就绪次数, 标题次数, 状态次数)
调试输出 (网页1.提交数据 (“file:///invalid”, {1,2,3}), 网页1.提交数据 (“http://127.0.0.1/”, {1,2,3}, “Content-Type: text/plain”))
调试输出 (网页1.标题, 网页1.是否正在下载 (), 网页1.是否就绪 ())
网页1.执行命令 (#到搜索页)
调试输出 (网页1.标题)
结束 ()
.子程序 _网页1_即将跳转, 逻辑型
返回 (网页1.地址 ＝ “取消.html”)
.子程序 _网页1_即将打开新窗口, 逻辑型
新窗口数 ＝ 新窗口数 ＋ 1
返回 (真)
.子程序 _网页1_载入开始
.如果真 (网页1.是否正在下载 ())
    载入次数 ＝ 载入次数 ＋ 1
.如果真结束
.子程序 _网页1_载入进度改变
.参数 进度百分比, 整数型
当前进度 ＝ 进度百分比
.子程序 _网页1_跳转完毕
跳转次数 ＝ 跳转次数 ＋ 1
.子程序 _网页1_载入完毕
完成次数 ＝ 完成次数 ＋ 1
.子程序 _网页1_已就绪
.如果真 (网页1.是否就绪 ())
    就绪次数 ＝ 就绪次数 ＋ 1
.如果真结束
.子程序 _网页1_命令状态被改变
.参数 命令, 整数型
.参数 是否被允许, 逻辑型
.如果真 (命令 ＝ #后退)
    允许后退 ＝ 是否被允许
.如果真结束
.子程序 _网页1_标题被改变
标题次数 ＝ 标题次数 ＋ 1
.子程序 _网页1_状态文本被改变
状态次数 ＝ 状态次数 ＋ 1
)ecc";
    expectProject(p, "2 假 假 真 假\n4 真 真 真\n第一页 第一页.html text/html 假 真\n"
                     "第二页 第二页.html 真 1\n第一页 假\n第二页 真\n"
                     "第一页 就绪 100 6 6 6 6 5 12\n假 假\n第一页 假 真\n搜索浏览记录\n");
    const auto original = source;
    for (auto name : {"取浏览器对象", "取文档对象"}) {
        source = original;
        source.replace("结束 ()", Bytes("网页1.") + name + " ()\n结束 ()");
        try {
            compile(p, Output::Check);
        } catch (const Error &e) {
            require(e.message.contains("COM"), "浏览框 COM 接口诊断 " + e.message);
            continue;
        }
        fail("不应将浏览框 COM 对象当作可移植接口");
    }
}
} // namespace e::test
