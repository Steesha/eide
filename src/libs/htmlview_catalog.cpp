#include "catalog.hpp"

namespace e::catalog {
Library htmlviewLibrary() {
    Catalog c("HtmlView", "5014D8FA6DCA40b68FA626D8183666EB", "超文本浏览框支持库", 2, 2, 13);
    c.types << "超文本浏览框";
    c.typeEnglish[0] = "HtmlViewer";
    c.widgetTypes.insert(1);
    auto property = [&](const char *name, const char *alias, const char *type = "整数型") {
        c.props[1] << name;
        c.propTypes[1] << type;
        c.memberEnglish[1][name] = alias;
    };
    property("左边", "left");
    property("顶边", "top");
    property("宽度", "width");
    property("高度", "height");
    property("标记", "tag", "文本型");
    property("可视", "visible", "逻辑型");
    property("禁止", "disable", "逻辑型");
    property("鼠标指针", "MousePointer", "字节集");
    property("字体大小", "FontSize");
    property("离线浏览", "Offline", "逻辑型");
    property("静默", "Silent", "逻辑型");
    property("地址", "url", "文本型");
    property("状态条文本", "StatusText", "文本型");
    property("标题", "Caption", "文本型");
    property("允许设计时预览", "PreviewInDesignMode", "逻辑型");
    c.events[1] =
        QStringList{"即将跳转", "跳转完毕",       "载入开始",   "载入进度改变",   "载入完毕",
                    "已就绪",   "状态文本被改变", "标题被改变", "命令状态被改变", "即将打开新窗口"};
    c.eventSignatures[1]["即将跳转"] = {"逻辑型", {}};
    c.eventSignatures[1]["即将打开新窗口"] = {"逻辑型", {}};
    c.eventSignatures[1]["载入进度改变"] = {"", {"进度百分比, 整数型"}};
    c.eventSignatures[1]["命令状态被改变"] = {"", {"命令, 整数型", "是否被允许, 逻辑型"}};
    c.constants = QStringList{"前进", "后退",   "到首页", "到搜索页", "刷新",
                              "停止", "另存为", "打印",   "打印预览", "页面设置"};
    for (int i = 0; i < c.constants.size(); ++i)
        c.constantValues[c.constants.at(i)] = i;
    auto method = [&](int op, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> args, const char *description) {
        c.method(1, op, name, nullptr, result, args, false, description);
        c.signatures[op].english = alias;
    };
    method(0, "执行命令", "Execute", 0, {{"欲执行的命令", integer}},
           "前进、后退、回首页、搜索浏览记录、刷新、停止、另存为、打印、打印预览或页面设置。");
    method(
        1, "跳转", "Navigate", 0,
        {{"欲打开文档地址", string}, {"CHM文件名称", string, optional}, {"目标窗口名称", string, optional}},
        "浏览本地文档或明确指定的 HTTP(S) 页面。仅显示静态内容，不执行脚本、ActiveX 或 CHM。新窗口名称相同时复用窗口。");
    method(2, "取文档类型", "GetType", string, {}, "返回当前文档的 MIME 类型，例如 text/html。");
    method(3, "是否正在下载", "GetBusy", boolean, {}, "载入文档期间返回真。");
    method(4, "是否就绪", "IsReady", boolean, {}, "浏览框当前可以接受普通操作时返回真。");
    method(
        8, "提交数据", "HttpPost", boolean,
        {{"URL", string}, {"数据", binary}, {"数据头", string, optional}},
        "向指定 HTTP(S) 地址提交字节集。可设置 Content-Type、Accept 和 Accept-Language，不携带登录状态。");
    for (int i : {11, 12}) {
        const bool browser = i == 11;
        method(i, browser ? "取浏览器对象" : "取文档对象", browser ? "GetBrowser" : "GetDocument", 0x10030,
               {}, "需要 Windows Internet Explorer COM 接口。");
        c.signatures[i].result = "对象";
        c.unavailableCommands[i] = Str("需要 Internet Explorer 的 ") +
                                   (browser ? "IWebBrowser2" : "IHTMLDocument2") +
                                   " COM 接口，原生静态文档浏览框不提供此对象";
    }
    return c;
}
} // namespace e::catalog
