#include "catalog.hpp"

namespace e::catalog {
Library scriptLibrary() {
    Catalog c("script", "EDF19861DC454d15BA0B9E3FF9CA4F57", "脚本语言支持组件", 2, 0, 4);
    c.types << "脚本组件";
    c.typeEnglish[0] = "Script";
    c.widgetTypes.insert(1);
    c.constants << "无超时";
    c.constantEnglish[0] = "NoTimeOut";
    c.constantValues["无超时"] = -1;
    auto add = [&](const char *name, const char *alias, const char *type) {
        c.props[1] << name;
        c.memberEnglish[1][name] = alias;
        c.propTypes[1] << type;
    };
    add("左边", "left", "整数型");
    add("顶边", "top", "整数型");
    add("宽度", "width", "整数型");
    add("高度", "height", "整数型");
    add("标记", "tag", "文本型");
    add("可视", "visible", "逻辑型");
    add("禁止", "disable", "逻辑型");
    add("鼠标指针", "MousePointer", "字节集");
    add("语言", "Language", "文本型");
    add("错误信息", "ErrorInfo", "文本型");
    add("超时", "TimeOut", "整数型");
    c.method(
        1, 0, "执行", nullptr, boolean, {{"脚本代码", string}}, false,
        "执行 JScript 或 VBScript 的标量计算、条件、循环和函数子集。空代码重用前次脚本。"
        "仅可使用内置数学及文本函数，无宿主、外部对象或动态代码接口。无超时仍限制运算步数、深度及容量。");
    c.method(1, 1, "计算表达式", nullptr, string, {{"表达式", string}}, false,
             "在当前脚本中计算表达式并返回文本。出错时返回空文本，具体原因见错误信息。");
    c.method(1, 2, "清除", nullptr, 0, {}, false, "清除当前脚本、变量及自定义函数。");
    c.method(1, 3, "运行", nullptr, string, {{"过程或函数名", string}, {"参数", 0x80000000, optional | 64}},
             false, "按名称调用脚本内的函数或过程，支持数值、逻辑和文本参数。无返回值时返回空文本。");
    c.signatures[0].english = "Execute";
    c.signatures[1].english = "CalculateExp";
    c.signatures[2].english = "Reset";
    c.signatures[3].english = "Run";
    c.signatures[3].variadic = true;
    for (auto &sig : c.signatures)
        sig.abi->flags = 32768 | (sig.variadic ? 32 : 0);
    return c;
}
} // namespace e::catalog
