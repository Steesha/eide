#include "catalog.hpp"

namespace e::catalog {
Library gridLibrary() {
    Catalog c("eGrid", "0B4337DA651B4b619ACF61334A7E8B47", "高级表格支持库", 2, 11, 72);
    c.types << "高级表格" << "表格常量";
    c.widgetTypes.insert(1);
    c.typeEnglish = {{0, "EGrid"}, {1, "EGridConst"}};
    auto property = [&](const char *name, const char *alias, const char *type) {
        c.props[1] << name;
        c.propTypes[1] << type;
        c.memberEnglish[1][name] = alias;
    };
    property("左边", "left", "整数型");
    property("顶边", "top", "整数型");
    property("宽度", "width", "整数型");
    property("高度", "height", "整数型");
    property("标记", "tag", "文本型");
    property("可视", "visible", "逻辑型");
    property("禁止", "disable", "逻辑型");
    property("鼠标指针", "MousePointer", "字节集");
    property("表格线颜色", "LineColor", "整数型");
    property("背景颜色", "BkColor", "整数型");
    property("文字颜色", "TextColor", "整数型");
    property("点燃色", "LightColor", "整数型");
    property("显示表格线", "LineType", "整数型");
    property("允许调整行高", "IsResizeHeight", "逻辑型");
    property("允许调整列宽", "IsResizeWidth", "逻辑型");
    property("行高", "RowHeight", "整数型");
    property("列宽", "ColWidth", "整数型");
    property("行数", "RowCount", "整数型");
    property("列数", "ColCount", "整数型");
    property("表头行数", "HeadRowCount", "整数型");
    property("表头列数", "HeadColCount", "整数型");
    property("是否可编辑", "IsEdit", "逻辑型");
    property("显示打印对话框", "IsShowDiglog", "逻辑型");
    property("允许选择块", "CanSelection", "逻辑型");
    property("显示打印按钮", "ShowPrintButton", "逻辑型");
    property("表头背景颜色", "FixedBkColor", "整数型");
    property("打印页码", "PrintPageNo", "整数型");
    property("打印日期", "PrintDate", "整数型");
    property("回车键功能", "EnterFunction", "整数型");
    property("响应表头被单击", "ProcessClickFixed", "逻辑型");
    property("选择整行", "SelectRow", "逻辑型");
    property("选择区背景", "SelectBkColor", "整数型");
    property("打印缩放至页宽", "SizeToWidth", "逻辑型");
    property("表格线宽度", "LineWidth", "整数型");
    property("选择区文字颜色", "SelectColor", "整数型");
    property("单元格显示零", "ShowZeroInNumCell", "逻辑型");
    property("客户区背景颜色", "ClientBackColor", "整数型");
    property("边框", "BorderStyle", "整数型");

    c.events[1] = QStringList{"光标位置改变", "将被编辑",     "结束编辑",   "行高被改变", "列宽被改变",
                              "被单击",       "列表项被选择", "可否被编辑", "表头被单击", "表头被双击"};
    c.eventSignatures[1]["行高被改变"] = {"", {"行号, 整数型"}};
    c.eventSignatures[1]["列宽被改变"] = {"", {"列号, 整数型"}};
    c.eventSignatures[1]["被单击"] = {"", {"横向位置, 整数型", "纵向位置, 整数型"}};
    c.eventSignatures[1]["列表项被选择"] = {"", {"行号, 整数型", "列号, 整数型", "被选择文本, 文本型"}};
    c.eventSignatures[1]["可否被编辑"] = {"逻辑型", {}};
    for (auto event : {"表头被单击", "表头被双击"})
        c.eventSignatures[1][event] = {"逻辑型", {"行号, 整数型", "列号, 整数型"}};

    // .e stores the ordinal in this list, while formulas use the SDK value.
    auto constant = [&](const char *name, const char *alias, int value) {
        c.enumOrder[2] << name;
        c.enums[2][name] = value;
        c.memberEnglish[2][name] = alias;
    };
    constant("行斑马线", "RowLine", 1);
    constant("列斑马线", "ColumnLine", 2);
    constant("左对齐", "LeftAlign", 1);
    constant("居中对齐", "CenterAlign", 2);
    constant("右对齐", "RightAlign", 3);
    constant("文本型", "TextType", 1);
    constant("数值型", "NumericType", 2);
    constant("日期型", "DateType", 3);
    constant("列表型", "ComboType", 4);
    constant("选择型", "CheckType", 5);
    constant("图片型", "PhotoType", 6);
    constant("货币型", "MoneyType", 7);
    constant("不可编辑列表型", "NonEditableComboType", 8);
    constant("长日期格式", "LongDate", 1);
    constant("短日期格式1", "ShortDate1", 2);
    constant("短日期格式2", "ShortDate2", 3);
    constant("短日期格式3", "ShortDate3", 4);
    constant("美式格式1", "USDate1", 5);
    constant("美式格式2", "USDate2", 6);
    constant("美式格式3", "USDate3", 7);
    constant("美式格式4", "USDate4", 8);
    constant("人民币", "RMB", 1);
    constant("美元", "Dollar", 2);
    constant("欧元", "Euro", 3);
    constant("英镑", "Pound", 4);
    constant("自定义货币", "Custom", 5);
    constant("平铺", "Tile", 1);
    constant("拉伸", "Stretch", 2);
    constant("居中", "Center", 3);
    constant("左上角", "LeftTop", 4);
    constant("适合大小", "GoodSize", 5);
    constant("加", "Add", 1);
    constant("减", "Dec", 2);
    constant("乘", "Mul", 3);
    constant("除", "Div", 4);
    constant("单斜线", "SingleLine", 1);
    constant("双斜线", "DoubleLine", 2);
    constant("交叉线", "CrossLine", 3);
    constant("左边距", "LeftMargin", 1);
    constant("右边距", "RightMargin", 2);
    constant("上边距", "TopMargin", 3);
    constant("下边距", "BottomMargin", 4);
    constant("页眉", "HeaderHeight", 5);
    constant("页脚", "FooterHeight", 6);
    constant("表头与表格间隔", "Space", 7);

    constexpr Id any = 0x80000000, printer = 0x10021, font = 0x10004;
    Parameter row{"行号", integer}, col{"列号", integer};
    Parameter top{"起始行", integer}, left{"起始列", integer};
    Parameter bottom{"终止行", integer, optional}, right{"终止列", integer, optional};
    auto method = [&](int id, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> args = {}, const char *help = "") {
        c.method(1, id, name, nullptr, result, args, false, help);
        c.signatures[id].english = alias;
    };
    method(0, "置光标", "SetCaret", 0, {row, col}, "行列从 0 开始。指定无效位置时隐藏光标。");
    method(1, "选择区域", "Select", 0, {top, left, bottom, right}, "省略终止行列时仅选择起始单元格。");
    method(2, "全部选择", "SelectAll", 0);
    method(3, "取光标行号", "CaretRow", integer);
    method(4, "取光标列号", "CaretCol", integer);
    method(5, "取选择起始行", "SelMinRow", integer);
    method(6, "取选择起始列", "SelMinCol", integer);
    method(7, "取选择终止行", "SelMaxRow", integer);
    method(8, "取选择终止列", "SelMaxCol", integer);
    method(9, "置数据", "SetData", boolean, {row, col, {"数据类型", integer}, {"数据", any}},
           "文本型可传入文本或数值，选择型传入逻辑值，图片型接受图像字节集或文件名。");
    method(10, "取数据", "GetData", any, {row, col},
           "选择格返回逻辑值，图片格返回字节集，表头及其他格返回文本。");
    method(11, "剪切选定文本", "CutSelectText", 0);
    method(12, "复制选定文本", "CopySelectText", 0);
    method(13, "粘贴", "PasteText", 0);
    method(14, "显示斑马线", "ShowZebraLine", 0,
           {{"行列", integer}, {"奇数行列颜色", integer}, {"偶数行列颜色", integer}});
    method(15, "取字体名", "GetFontName", string, {row, col});
    method(16, "置字体名", "SetFontName", boolean, {top, left, bottom, right, {"字体名", string}});
    method(17, "取字体尺寸", "GetFontSize", integer, {row, col});
    method(18, "置字体尺寸", "SetFontSize", boolean, {top, left, bottom, right, {"字体尺寸", integer}});
    method(19, "取字体属性", "GetFontAttr", integer, {row, col});
    method(20, "置字体属性", "SetFontAttr", boolean,
           {top, left, bottom, right, {"字体属性", integer, optional}},
           "字体属性按位合并，粗体 1、斜体 2、下划线 4、删除线 8。");
    method(21, "取单元格文字颜色", "GetTextColor", integer, {row, col});
    method(22, "置单元格文字颜色", "SetTextColor", boolean,
           {top, left, bottom, right, {"文字颜色", integer}});
    method(23, "取单元格背景颜色", "GetBk", integer, {row, col});
    method(24, "置单元格背景颜色", "SetBk", boolean, {top, left, bottom, right, {"背景颜色", integer}});
    method(25, "置对齐方式", "SetAlign", boolean, {top, left, bottom, right, {"对齐方式", integer}});
    method(26, "打印", "Print", 0);
    method(27, "打印预览", "PrintPreview", binary, {}, "返回首个打印页的 BMP 图像。");
    method(28, "清空下拉列表", "RemoveAll", 0);
    method(29, "添加下拉列表内容", "AddItem", 0, {{"列表内容", string}},
           "设置列表列之前，先将选项加入列表。");
    method(30, "置列类型", "SetColType", boolean, {col, {"单元格类型", integer}});
    method(31, "置行高", "SetRowHeight", boolean, {row, {"高度", integer}});
    method(32, "置列宽", "SetColWidth", boolean, {col, {"列宽", integer}});
    method(33, "置日期格式", "SetDateFormat", boolean, {col, {"日期格式", integer}});
    method(34, "置货币前缀", "SetMoneyPrefix", boolean,
           {col, {"货币类型", integer}, {"自定义前缀", string, optional}});
    method(35, "置图片显示方式", "SetShowType", boolean, {col, {"显示方式", integer}});
    method(36, "删除行", "DeleteRow", boolean, {row});
    method(37, "删除列", "DeleteCol", boolean, {col});
    method(38, "插入行", "InsertRow", boolean,
           {{"行标题名", string, optional}, {"行号", integer, optional}});
    method(39, "插入列", "InsertCol", boolean,
           {{"列标题名", string, optional}, {"列号", integer, optional}});
    method(40, "置计算公式", "SetAutoCala", boolean,
           {{"列号1", integer}, {"列号2", integer}, {"计算操作符", integer}, {"结果列", integer}},
           "计算列要求操作数和结果均为数值型或货币型。");
    method(41, "置单元格小数位数", "SetBitCount", boolean, {col, {"小数位数", integer}});
    method(42, "置自动换行", "SetWordBreak", boolean,
           {top, left, bottom, right, {"是否自动换行", boolean, 1, 1}});
    method(43, "取行高", "GetRowHeight", integer, {row});
    method(44, "取列宽", "GetColWidth", integer, {col});
    method(45, "插入下拉列表项", "InsertItem", boolean, {col, {"列表项", string}});
    method(46, "置打印表头", "SetPrintHeader", boolean,
           {{"表头名称", string},
            {"字体名称", string},
            {"字体尺寸", integer, optional},
            {"是否为粗体", boolean, optional},
            {"对齐方式", integer, optional}});
    method(47, "加线条", "AddLine", 0, {row, col, {"斜线种类", integer, optional}});
    method(48, "删线条", "RemoveLine", 0, {row, col});
    method(49, "置边距", "SetExtra", 0, {top, left, bottom, right, {"边距", integer, 1, 9}},
           "边距以 0.1 毫米为单位。");
    method(50, "取边距", "GetExtra", integer, {row, col});
    method(51, "置密码方式", "SetPwdMode", 0, {top, left, bottom, right, {"设置值", boolean}});
    method(52, "取密码方式", "GetPwdMode", boolean, {row, col});
    method(53, "置只读方式", "SetReadOnly", 0, {top, left, bottom, right, {"设置值", boolean}});
    method(54, "取只读方式", "GetReadOnly", boolean, {row, col});
    method(55, "存到文件", "SaveToFile", boolean, {{"表格文件名", string}},
           "保存高级表格的原生文件，包含数据、格式和公式。");
    method(56, "从文件读", "ReadFromFile", boolean, {{"表格文件名", string}},
           "读取本运行库保存的高级表格文件。");
    method(57, "清空数据", "ClearData", 0);
    method(58, "合并", "MergeCell", 0, {top, left, bottom, right});
    method(59, "分解", "BreakCell", 0, {row, col});
    method(60, "打印到打印机", "PrintTo", 0, {{"打印机对象", printer}});
    method(61, "取列类型", "GetColType", integer, {col});
    method(62, "清空单元格数据", "ClearCellData", boolean, {top, left, bottom, right});
    method(63, "取单元格行高", "GetCellHeight", integer,
           {{"行号", integer, optional}, {"列号", integer, optional}});
    method(64, "取单元格列宽", "GetCellWidth", integer,
           {{"行号", integer, optional}, {"列号", integer, optional}});
    method(65, "置打印页边距", "SetMargin", 0, {{"页边距类型", integer}, {"设置值", integer}},
           "打印边距以 0.1 毫米为单位。");
    method(66, "置累加公式", "SetAddCells", boolean,
           {col, top, {"终止行", integer}, {"结果行", integer, optional}},
           "默认把结果写入终止行的下一行。结果位置必须在求和范围之外。");
    method(67, "取对齐方式", "GetAlign", integer, {row, col});
    method(68, "刷新单元格", "RefreshCell", 0);
    method(69, "删除累加公式", "DeleteAddCol", boolean, {col}, "列号为 -1 时移除所有累加公式。");
    method(70, "客户区背景颜色", "ClientBackgroundColor", integer, {{"颜色值", integer, optional}});
    method(71, "置编辑状态字体和颜色", "SetEditFontAndColor", 0,
           {{"字体", font, optional}, {"文本颜色", integer, optional}, {"背景颜色", integer, optional}},
           "仅在将被编辑事件内修改当前编辑器的样式。");
    c.signatures[60].args[0] = "打印机对象 打印机";
    c.signatures[71].args[0] = "[字体 字体]";
    c.group[70] = 0;
    return c;
}
} // namespace e::catalog
