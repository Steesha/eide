#include "catalog.hpp"
#include "vclbase.hpp"

namespace e::catalog {
Library vclbaseLibrary() {
    Catalog c("vclbase", "{6793B367-79D9-43F3-88B7-5EB6CF04B618}", "VCLBase", 1, 0, 35);
    vcl::addWidgets(c, vcl::definitions());
    c.eventSignatures[4]["列被移动"] = {"", {"被移动的列, 整数型", "要移动到的位置, 整数型"}};
    c.eventSignatures[4]["行被移动"] = {"", {"被移动的行, 整数型", "要移动到的位置, 整数型"}};
    c.eventSignatures[4]["单元格被选择"] = {"逻辑型", {"行, 整数型", "列, 整数型"}};
    c.eventSignatures[9]["数据被录入"] = {"", {"键, 整数型"}};
    auto &events = c.eventSignatures[12];
    events["列表被下拉"] = {"文本型", {"键, 文本型"}};
    events["数据被确认"] = {"", {"行, 整数型", "列, 整数型", "键, 文本型", "值, 文本型"}};
    events["刷新表格"] = {"",
                          {"行, 整数型", "列, 整数型", "左边, 整数型", "顶边, 整数型", "右边, 整数型",
                           "底边, 整数型", "状态, 整数型"}};
    events["取掩码"] = {"文本型", {"行, 整数型", "列, 整数型"}};
    events["取文本"] = {"文本型", {"行, 整数型", "列, 整数型"}};
    events["行被删除"] = {"", {"起始位置, 整数型", "结束位置, 整数型"}};
    events["选中表格被改变"] = {"逻辑型", {"行, 整数型", "列, 整数型"}};
    events["置文本"] = {"", {"行, 整数型", "列, 整数型", "值, 文本型"}};
    for (auto id : {17, 18})
        c.eventSignatures[id]["正在改变大小"] = {"逻辑型", {"大小, 整数型, 参考"}};

    auto method = [&](int type, int number, const char *name, Id result,
                      std::initializer_list<Parameter> args = {}, const char *help = "") {
        c.method(type, number, name, nullptr, result, args, false, help);
    };
    Parameter row{"行", integer}, column{"列", integer}, index{"索引", integer}, item{"项目索引", integer};
    Parameter key{"键名称", string}, value{"值", string};
    method(3, 0, "设置提示", 0, {{"内容", string}});
    method(4, 1, "取单元格文本", string, {row, column});
    method(4, 2, "置单元格文本", boolean, {row, column, value});
    method(4, 3, "取单元格附加数据", integer, {row, column});
    method(4, 4, "置单元格附加数据", boolean, {row, column, {"值", integer}});
    method(5, 5, "加入项目", boolean,
           {{"项目文本", string},
            {"图片索引", integer, optional},
            {"选中图片索引", integer, optional},
            {"缩进", integer, optional},
            {"项目数值", integer, optional}});
    constexpr auto out = optional | ref;
    method(5, 6, "取项目", boolean,
           {item,
            {"项目文本", string, out},
            {"图片索引", integer, out},
            {"选中图片索引", integer, out},
            {"缩进", integer, out},
            {"项目数值", integer, out}});
    method(5, 7, "修改项目", boolean,
           {item,
            {"项目文本", string, optional},
            {"图片索引", integer, optional},
            {"选中图片索引", integer, optional},
            {"缩进", integer, optional},
            {"项目数值", integer, optional}});
    method(5, 8, "取项目数", integer);
    method(6, 9, "打开", boolean);
    method(7, 10, "打开", boolean);
    method(7, 11, "关闭", 0);
    method(12, 12, "置文本", boolean, {row, column, {"内容", string}});
    method(12, 13, "取文本", string, {row, column});
    method(12, 14, "置类型", boolean, {index, {"类型", integer}});
    method(12, 15, "取类型", integer, {index});
    method(12, 16, "置下拉列表文本", boolean, {index, {"列表项", string}});
    method(12, 17, "取下拉列表文本", string, {index});
    method(12, 18, "置只读", boolean, {index, {"只读", boolean}});
    method(12, 19, "取只读", boolean, {index});
    method(12, 20, "置掩码", boolean, {index, {"掩码", string}});
    method(12, 21, "取掩码", string, {index});
    method(12, 22, "置键名称", boolean, {index, {"名称", string}});
    method(12, 23, "取键名称", string, {index});
    method(12, 24, "置最大输入长度", boolean, {index, {"长度", integer}});
    method(12, 25, "取最大输入长度", integer, {index});
    method(12, 26, "置值", boolean, {key, value});
    method(12, 27, "取值", string, {key});
    method(12, 28, "置选择区", boolean,
           {{"左边", integer}, {"顶边", integer}, {"右边", integer}, {"底边", integer}});
    method(
        12, 29, "取选择区", boolean,
        {{"左边", integer, ref}, {"顶边", integer, ref}, {"右边", integer, ref}, {"底边", integer, ref}});
    method(12, 30, "有下拉列表", boolean, {index});
    method(12, 31, "删除行", boolean, {{"行索引", integer}});
    method(12, 32, "查找行", integer, {key});
    method(12, 33, "插入行", integer, {key, value, {"添加", boolean}});
    method(15, 34, "打开", boolean);
    for (int op : {6, 29})
        c.signatures[op].abi->flags |= writeback;
    return c;
}
} // namespace e::catalog
