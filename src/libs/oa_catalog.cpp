#include "catalog.hpp"

namespace e::catalog {
Library oaWidgets() {
    Catalog c("eOALib", "05B2708EF81049a78EED8531D4A8DFB9", "办公组件支持库", 4, 0, 287);
    c.types = QStringList{"办公组件", "页面接口", "工作表接口", "对象接口", "表格接口", "修订接口",
                          "页面边距", "中文字号", "位置",       "对象种类", "文本位置", "文字类型",
                          "横向对齐", "纵向对齐", "图表类型",   "填充类型"};
    c.typeEnglish = {{0, "OStar"},     {1, "IPage"},      {2, "IWorkSheete"}, {3, "IObject"},
                     {4, "ITable"},    {5, "IEmend"},     {6, "PageMargin"},  {7, "CnFontSize"},
                     {8, "Position"},  {9, "ObjectType"}, {10, "TextPos"},    {11, "TextType"},
                     {12, "HorAlign"}, {13, "VerAlign"},  {14, "ChartType"},  {15, "FillType"}};
    c.widgetTypes = {1};
    c.props[1] = QStringList{"左边",           "顶边",
                             "宽度",           "高度",
                             "标记",           "可视",
                             "禁止",           "鼠标指针",
                             "文本框自动增高", "右键菜单",
                             "工作表菜单",     "水平标尺",
                             "垂直标尺",       "打印参数设置对话框"};
    c.propTypes[1] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型",
                                 "字节集", "逻辑型", "逻辑型", "逻辑型", "逻辑型", "逻辑型", "逻辑型"};
    c.memberEnglish[1] = {{"可视", "visible"},
                          {"右键菜单", "ContextMenu"},
                          {"垂直标尺", "VerRuler"},
                          {"宽度", "width"},
                          {"工作表菜单", "WorkSheetMenu"},
                          {"左边", "left"},
                          {"打印参数设置对话框", "PrintSetupDlg"},
                          {"文本框自动增高", "TextBoxAutoInc"},
                          {"标记", "tag"},
                          {"水平标尺", "HorRuler"},
                          {"禁止", "disable"},
                          {"顶边", "top"},
                          {"高度", "height"},
                          {"鼠标指针", "MousePointer"}};
    c.events[1] =
        QStringList{"组件鼠标左键被按下", "组件被双击",     "组件鼠标左键被放开", "字体被改变",
                    "字号被改变",         "即将打开文件",   "打开文件完毕",       "即将保存文件",
                    "保存文件完毕",       "单元格结束编辑", "单元格开始编辑",     "按钮对象被单击",
                    "单元格被单击",       "组件按下某键",   "右键菜单被弹出",     "自定义右键菜单项被单击"};
    c.eventSignatures[1]["单元格开始编辑"] = {"", {"单元格别名, 文本型", "单元格内容, 文本型"}};
    c.eventSignatures[1]["单元格结束编辑"] = {"", {"单元格别名, 文本型", "单元格内容, 文本型"}};
    c.eventSignatures[1]["单元格被单击"] = {"", {"单元格别名, 文本型", "单元格内容, 文本型"}};
    c.eventSignatures[1]["字体被改变"] = {"", {"字体名称, 文本型"}};
    c.eventSignatures[1]["字号被改变"] = {"", {"字号, 整数型"}};
    c.eventSignatures[1]["按钮对象被单击"] = {"", {"按钮别名, 文本型"}};
    c.eventSignatures[1]["组件按下某键"] = {"", {"键代码, 整数型", "Ctrl键被按下, 逻辑型"}};
    c.eventSignatures[1]["自定义右键菜单项被单击"] = {"", {"菜单项标题, 文本型"}};
    constexpr Id font = 0x10004;
    auto method = [&](int id, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> params = {}, bool array = false) {
        c.method(1, id, name, nullptr, result, params, array);
        c.signatures[id].english = alias;
    };
    method(0, "打开文件", "OpenFile", boolean,
           {{"文件名", string},
            {"密码", string, optional},
            {"是否显示打开文件对话框", boolean, optional},
            {"是否显示密码对话框", boolean, optional}});
    method(1, "保存文件", "SaveFile", boolean, {{"文件名", string}});
    method(2, "新建文件", "NewFile", 0);
    method(3, "另存为", "SaveAs", 0, {{"文件名", string}});
    method(4, "另存为文本文件", "SaveAsText", boolean, {{"文件名", string}});
    method(5, "保存到FTP", "SaveToFtp", boolean,
           {{"FTP服务器地址", string},
            {"用户名", string, optional},
            {"密码", string, optional},
            {"文件名", string}});
    method(6, "保存到临时文件", "SaveToTmpFile", string, {{"文件名", string}});
    method(7, "取文件内容", "GetFileBin", binary);
    method(8, "置文件内容", "SetFileBin", string, {{"文件内容", binary}});
    method(9, "保护文档", "ProtectDocument", 0);
    method(10, "设置密码", "SetFilePassword", 0);
    method(11, "置修改状态", "SetModifiedFlag", 0, {{"是否已修改", boolean}});
    method(12, "是否已修改", "IsModified", boolean);
    method(13, "取文件路径", "GetPathName", string);
    method(14, "查找", "Find", 0);
    method(15, "替换文本", "ReplaceText", 0,
           {{"欲被替换的文本", string}, {"用作替换的文本", string}, {"是否区分大小写", boolean}});
    method(16, "插入时间", "InsertDate", 0);
    method(17, "插入页码", "InsertPageNo", 0);
    method(18, "插入符号", "InsertSymbol", 0);
    method(19, "复制", "Copy", 0);
    method(20, "粘贴", "Paste", 0);
    method(21, "剪切", "Cut", 0);
    method(22, "撤消", "Undo", 0);
    method(23, "清除", "Clear", 0);
    method(26, "取页面接口", "GetIPage", 2);
    method(52, "置文档保护类型", "", boolean, {{"保护类型", integer}});
    method(53, "取工作表接口", "GetIWorkSheet", 3);
    method(70, "取对象接口", "GetIPagey", 4);
    method(112, "重复", "Redo", 0);
    method(120, "全选", "SelectAll", 0);
    method(124, "替换", "Replace", 0);
    method(138, "取表格接口", "GetIPagey", 5);
    method(204, "取选择区字体", "GetSelFont", font);
    method(205, "置选择区字体", "SetSelFont", 0, {{"字体", font}});
    method(206, "置默认字体", "SetSelFont", 0, {{"字体", font}});
    method(207, "取选择区文本颜色", "GetSelTextColor", integer);
    method(208, "置选择区文本颜色", "SetSelTextColor", 0, {{"文本颜色", integer}});
    method(209, "取选择区文本底纹", "GetSelTextShading", boolean);
    method(210, "置选择区文本底纹", "SetSelTextShading", 0, {{"是否设置底纹", boolean}});
    method(211, "可否增大字体", "CanEnlargeFont", boolean);
    method(212, "可否减小字体", "CanReduceFont", boolean);
    method(213, "增大字体", "EnlargeFont", 0);
    method(214, "减小字体", "ReduceFont", 0);
    method(216, "插入文本", "InsertText", 0,
           {{"对象名", string, optional}, {"插入位置", 11}, {"文本", string}});
    method(217, "取段落对齐", "GetCurParaAlign", integer);
    method(218, "置段落对齐", "SetCurParaAlign", 0, {{"对齐方式", 13}});
    method(219, "是否首行缩进", "CurParaHasIndent", boolean);
    method(220, "置首行缩进", "SetCurParaIndent", 0, {{"是否首行缩进", boolean}});
    method(221, "取文字类型", "GetSelTextType", integer);
    method(222, "置文字类型", "SetSelTextType", 12, {{"文字类型", 12}});
    method(223, "置行属性", "SetRowAttr", 0,
           {{"行间距", integer}, {"横行对齐方式", 13}, {"纵向对齐方式", 14}, {"左缩进", integer}});
    method(224, "添加用户", "AddUser", boolean, {{"用户名", string}});
    method(225, "删除用户", "DeleteUser", 0, {{"用户名", string}});
    method(226, "取当前用户", "GetCurUser", string);
    method(227, "置当前用户", "SetCurUser", 0, {{"用户名", string}});
    method(228, "禁止刷新", "DisableInvalidate", 0);
    method(229, "恢复刷新", "EnableInvalidate", 0);
    method(230, "导入数据", "ImportData", 0);
    method(231, "文本菜单", "TextMenu", 0);
    method(232, "URL", "URL", 0, {{"文本", string}});
    method(233, "取可用字体", "GetSysFonts", string, {}, true);
    method(234, "段落设置", "ParaSetting", 0);
    method(242, "取显示比例", "GetDispScale", integer);
    method(243, "置显示比例", "SeDispScale", 0, {{"显示比例", integer}});
    method(259, "取修订接口", "GetIEmend", 6);
    method(273, "打印", "Print", 0, {{"是否设置打印参数", boolean, optional}});
    method(274, "打印预览", "PrintPreview", 0);
    method(275, "打印设置", "PrintSetup", 0);
    method(276, "置打印方向", "SetPrintOrient", 0, {{"是否置为横向", boolean, 1, 1}});
    method(277, "字体设置", "FontSetting", 0);
    method(281, "置字体预览文本", "SetFontPreview", 0, {{"预览文本", string, 1}});
    c.signatures[281].defaults[0] = "办公组件 Ewd";
    method(282, "置程序名称", "SetAppName", 0, {{"程序名称", string}});
    c.members[1] = {0,   1,   2,   3,   4,   5,   6,   7,   8,   9,   52,  10,  11,  12,  13,
                    14,  124, 15,  16,  17,  18,  19,  20,  21,  22,  112, 120, 23,  204, 205,
                    206, 207, 208, 209, 210, 211, 212, 213, 214, 277, 216, 217, 218, 219, 220,
                    221, 222, 223, 224, 225, 226, 227, 228, 229, 230, 231, 232, 233, 234, 242,
                    243, 273, 274, 275, 276, 281, 26,  53,  70,  138, 259, 282};
    c.unavailableCommands[5] = "不提供 FTP 传输，请将文档保存为本地文件";
    c.unavailableCommands[9] = "原版 EWD 文档保护功能不可用";
    c.unavailableCommands[10] = "不支持设置 EWD 打开密码";
    c.unavailableCommands[52] = "不支持 EWD 的保护策略";
    c.unavailableCommands[232] = "原生文档组件不访问外部 URL";
    method(285, "取错误信息", "LastError", string);
    for (int i : {206, 211, 212, 223, 224, 225, 232, 276}) {
        c.group[i] = 0;
        c.signatures[i].abi->flags |= 4;
    }
    c.extensionCommands = {"办公组件.取错误信息"};
    // The assembled library fills these IDs from the .ecc objects, record and enums.
    for (int i = 1; i < c.types.size(); ++i)
        c.types[i].clear();
    return c;
}

void addOaPlatform(Catalog &c) {
    constexpr Id font = 0x10004, real = 0x80000601, small = 0x80000201;
    const Parameter page{"实例", c.object("平台办公页面", "e_oa_new", 1)};
    const Parameter sheet{"实例", c.object("平台办公工作表", "e_oa_new", 1)};
    const Parameter element{"实例", c.object("平台办公对象", "e_oa_new", 1)};
    const Parameter table{"实例", c.object("平台办公表格", "e_oa_new", 1)};
    const Parameter revision{"实例", c.object("平台办公修订", "e_oa_new", 1)};
    for (auto id : {page.type, sheet.type, element.type, table.type, revision.type})
        c.objectFamilies[c.types.at(id - 1)] = "办公接口";

    c.command(2525, "平台办公接口是否为空", "e_oa_25", boolean, {page});
    c.command(2527, "平台办公页面取大小", "e_oa_27", 0,
              {page, {"宽度", integer, optional | ref}, {"高度", integer, optional | ref}});
    c.command(2528, "平台办公页面置大小", "e_oa_28", 0,
              {page, {"宽度", integer, optional | presence}, {"高度", integer, optional | presence}});
    c.command(2529, "平台办公页面取边距", "e_oa_29", 0,
              {page,
               {"左边距", integer, ref},
               {"上边距", integer, ref},
               {"右边距", integer, ref},
               {"下边距", integer, ref}});
    c.command(2530, "平台办公页面置边距", "e_oa_30", 0,
              {page, {"左边距", integer}, {"上边距", integer}, {"右边距", integer}, {"下边距", integer}});
    c.command(2531, "平台办公页面取方向", "e_oa_31", boolean, {page});
    c.command(2532, "平台办公页面置方向", "e_oa_32", 0, {page, {"是否置为纵向", boolean}});
    c.command(2533, "平台办公页面显示边距标志", "e_oa_33", 0, {page, {"是否显示", boolean}});
    c.command(2534, "平台办公页面插入页眉", "e_oa_34", 0, {page});
    c.command(2535, "平台办公页面插入页脚", "e_oa_35", 0, {page});
    c.command(2536, "平台办公页面取页眉", "e_oa_36", string, {page});
    c.command(2537, "平台办公页面置页眉", "e_oa_37", 0,
              {page, {"页眉文本", string}, {"页眉对齐方式", integer}});
    c.command(2538, "平台办公页面取页脚", "e_oa_38", string, {page});
    c.command(2539, "平台办公页面置页脚", "e_oa_39", 0,
              {page, {"页脚文本", string}, {"页脚对齐方式", integer}});
    c.command(2540, "平台办公页面删除页眉", "e_oa_40", 0, {page});
    c.command(2541, "平台办公页面删除页脚", "e_oa_41", 0, {page});
    c.command(2542, "平台办公页面添加页", "e_oa_42", 0, {page});
    c.command(2543, "平台办公页面删除尾空页", "e_oa_43", 0, {page});
    c.command(2544, "平台办公页面可否删除当前页", "e_oa_44", boolean, {page});
    c.command(2545, "平台办公页面取页数", "e_oa_45", integer, {page});
    c.command(2546, "平台办公页面置当前页", "e_oa_46", 0, {page, {"页码", integer}});
    c.command(2547, "平台办公页面置光标位置", "e_oa_47", 0,
              {page, {"页码", integer}, {"文本框索引", integer}, {"行", integer}, {"列", integer}});
    c.command(2548, "平台办公页面置背景色", "e_oa_48", 0, {page, {"背景色", integer}});
    c.command(2549, "平台办公页面置底图", "e_oa_49", boolean,
              {page, {"图片文件名", string}, {"图片显示方式", small}});
    c.command(2550, "平台办公页面输出页面图像", "e_oa_50", boolean,
              {page, {"文件名", string}, {"页号", integer}, {"输出比例", integer}, {"是否镜像", boolean}});
    c.command(2551, "平台办公页面页面设置", "e_oa_51", 0, {page});
    c.command(2621, "平台办公页面删除当前页", "e_oa_121", 0, {page});

    c.command(2554, "平台办公工作表插入", "e_oa_54", boolean,
              {sheet, {"位置索引", small}, {"名称", string}});
    c.command(2555, "平台办公工作表新建", "e_oa_55", 0, {sheet, {"插入位置", integer}});
    c.command(2556, "平台办公工作表删除", "e_oa_56", boolean, {sheet, {"工作表名称", string}});
    c.command(2557, "平台办公工作表重命名", "e_oa_57", boolean,
              {sheet, {"原工作表名称", string}, {"新工作表名称", string}});
    c.command(2558, "平台办公工作表取当前", "e_oa_58", string, {sheet});
    c.command(2559, "平台办公工作表置当前", "e_oa_59", boolean, {sheet, {"工作表名称", string}});
    c.command(2560, "平台办公工作表重命名当前", "e_oa_60", 0, {sheet});
    c.command(2561, "平台办公工作表取文本", "e_oa_61", string, {sheet});
    c.command(2715, "平台办公工作表取字符数", "e_oa_215", integer, {sheet});
    c.command(2562, "平台办公工作表清空当前", "e_oa_62", 0, {sheet});
    c.command(2563, "平台办公工作表删除当前", "e_oa_63", 0, {sheet});
    c.command(2564, "平台办公工作表复制", "e_oa_64", 0, {sheet});
    c.command(2565, "平台办公工作表粘贴", "e_oa_65", 0, {sheet, {"欲粘贴到的位置", integer}});
    c.command(2567, "平台办公工作表取个数", "e_oa_67", integer, {sheet});
    c.command(2568, "平台办公工作表取索引", "e_oa_68", integer, {sheet, {"工作表名称", string}});
    c.command(2569, "平台办公工作表取名称", "e_oa_69", string, {sheet, {"工作表索引", integer}});

    c.command(2524, "平台办公对象插入", "e_oa_24", 0, {element, {"种类", integer}});
    c.command(2571, "平台办公对象重命名", "e_oa_71", boolean,
              {element, {"旧名称", string}, {"新名称", string}});
    c.command(2572, "平台办公对象取当前类型", "e_oa_72", integer, {element});
    c.command(2573, "平台办公对象取当前名称", "e_oa_73", string, {element});
    c.command(2574, "平台办公对象取大小", "e_oa_74", 0,
              {element,
               {"对象名称", string},
               {"宽度", integer, optional | ref},
               {"高度", integer, optional | ref}});
    c.command(2575, "平台办公对象置大小", "e_oa_75", boolean,
              {element,
               {"对象名称", string},
               {"宽度", integer, optional | presence},
               {"高度", integer, optional | presence}});
    c.command(2576, "平台办公对象取位置", "e_oa_76", 0,
              {element,
               {"对象名称", string},
               {"左边", integer, optional | ref},
               {"顶边", integer, optional | ref}});
    c.command(2577, "平台办公对象置位置", "e_oa_77", boolean,
              {element,
               {"对象名称", string},
               {"左边", integer, optional | presence},
               {"顶边", integer, optional | presence}});
    c.command(2578, "平台办公对象显示别名", "e_oa_78", 0, {element, {"是否显示", boolean}});
    c.command(2579, "平台办公对象别名是否显示", "e_oa_79", boolean, {element});
    c.command(2635, "平台办公对象取所在页", "e_oa_135", integer, {element, {"对象名", string}});
    c.command(2580, "平台办公对象可否衬于文字下方", "e_oa_80", boolean, {element});
    c.command(2581, "平台办公对象可否顶对齐", "e_oa_81", boolean, {element});
    c.command(2582, "平台办公对象可否底对齐", "e_oa_82", boolean, {element});
    c.command(2583, "平台办公对象可否左对齐", "e_oa_83", boolean, {element});
    c.command(2584, "平台办公对象可否右对齐", "e_oa_84", boolean, {element});
    c.command(2585, "平台办公对象可否水平居中", "e_oa_85", boolean, {element});
    c.command(2586, "平台办公对象可否垂直居中", "e_oa_86", boolean, {element});
    c.command(2587, "平台办公对象可否置于顶层", "e_oa_87", boolean, {element});
    c.command(2588, "平台办公对象可否置于底层", "e_oa_88", boolean, {element});
    c.command(2589, "平台办公对象可否上移一层", "e_oa_89", boolean, {element});
    c.command(2590, "平台办公对象可否下移一层", "e_oa_90", boolean, {element});
    c.command(2591, "平台办公对象可否等宽", "e_oa_91", boolean, {element});
    c.command(2592, "平台办公对象可否等高", "e_oa_92", boolean, {element});
    c.command(2593, "平台办公对象可否等大小", "e_oa_93", boolean, {element});
    c.command(2594, "平台办公对象可否水平等距", "e_oa_94", boolean, {element});
    c.command(2595, "平台办公对象可否垂直等距", "e_oa_95", boolean, {element});
    c.command(2596, "平台办公对象衬于文字下方", "e_oa_96", 0, {element});
    c.command(2597, "平台办公对象顶对齐", "e_oa_97", 0, {element});
    c.command(2598, "平台办公对象底对齐", "e_oa_98", 0, {element});
    c.command(2599, "平台办公对象左对齐", "e_oa_99", 0, {element});
    c.command(2600, "平台办公对象右对齐", "e_oa_100", 0, {element});
    c.command(2601, "平台办公对象水平居中", "e_oa_101", 0, {element});
    c.command(2602, "平台办公对象垂直居中", "e_oa_102", 0, {element});
    c.command(2603, "平台办公对象置于顶层", "e_oa_103", 0, {element});
    c.command(2604, "平台办公对象置于底层", "e_oa_104", 0, {element});
    c.command(2605, "平台办公对象上移一层", "e_oa_105", 0, {element});
    c.command(2606, "平台办公对象下移一层", "e_oa_106", 0, {element});
    c.command(2607, "平台办公对象等宽", "e_oa_107", 0, {element});
    c.command(2608, "平台办公对象等高", "e_oa_108", 0, {element});
    c.command(2609, "平台办公对象等大小", "e_oa_109", 0, {element});
    c.command(2610, "平台办公对象水平等距", "e_oa_110", 0, {element});
    c.command(2611, "平台办公对象垂直等距", "e_oa_111", 0, {element});
    c.command(2613, "平台办公对象可否组合", "e_oa_113", boolean, {element});
    c.command(2614, "平台办公对象可否取消组合", "e_oa_114", boolean, {element});
    c.command(2615, "平台办公对象可否锁定当前对象", "e_oa_115", boolean, {element});
    c.command(2616, "平台办公对象组合", "e_oa_116", 0, {element});
    c.command(2617, "平台办公对象取消组合", "e_oa_117", 0, {element});
    c.command(2618, "平台办公对象锁定对象", "e_oa_118", 0,
              {element, {"对象名称", string}, {"锁定类型", integer}});
    c.command(2619, "平台办公对象锁定当前对象", "e_oa_119", 0, {element, {"是否锁定", boolean}});
    c.command(2626, "平台办公对象绝对锁定当前对象", "e_oa_126", 0, {element});
    c.command(2622, "平台办公对象选定对象", "e_oa_122", 0, {element, {"对象名称", string}});
    c.command(2623, "平台办公对象属性设置", "e_oa_123", 0, {element});
    c.command(2625, "平台办公对象取消选中", "e_oa_125", 0, {element});
    c.command(2636, "平台办公对象取文本框文本", "e_oa_136", string, {element, {"文本框名称", string}});
    c.command(2637, "平台办公对象置文本框文本", "e_oa_137", boolean,
              {element, {"文本框名称", string}, {"欲置的文本", string}});
    c.command(2736, "平台办公对象添加菜单项", "e_oa_236", boolean,
              {element, {"文本框或单元格的名称", string}, {"菜单项文本", string}});
    c.command(2737, "平台办公对象删除菜单项", "e_oa_237", boolean,
              {element, {"文本框或单元格的名称", string}, {"欲删除的菜单项索引", integer}});
    c.command(2738, "平台办公对象取菜单项目数", "e_oa_238", integer,
              {element, {"文本框或单元格的名称", string}});
    c.command(2786, "平台办公对象插入表格", "e_oa_286", boolean,
              {element, {"行数", integer}, {"列数", integer}, {"名称", string}});
    c.command(2627, "平台办公对象取水印颜色", "e_oa_127", integer, {element});
    c.command(2628, "平台办公对象置水印颜色", "e_oa_128", 0, {element, {"颜色值", integer}});
    c.command(2629, "平台办公对象取水印字体", "e_oa_129", font, {element});
    c.command(2630, "平台办公对象置水印字体", "e_oa_130", 0, {element, {"文字字体", font}});
    c.command(2631, "平台办公对象取水印输出方向", "e_oa_131", boolean, {element});
    c.command(2632, "平台办公对象置水印输出方向", "e_oa_132", boolean,
              {element, {"是否水平输出", boolean}});
    c.command(2633, "平台办公对象取水印文本", "e_oa_133", string, {element});
    c.command(2634, "平台办公对象置水印文本", "e_oa_134", 0, {element, {"文本", string}});
    c.command(2750, "平台办公对象画圆线", "e_oa_250", 0,
              {element,
               {"圆心横坐标", integer},
               {"圆心纵坐标", integer},
               {"半径", integer},
               {"起始角度", integer},
               {"结束角度", integer},
               {"类型", integer}});
    c.command(2751, "平台办公对象画椭圆", "e_oa_251", 0,
              {element,
               {"左上角横坐标", integer},
               {"左上角纵坐标", integer},
               {"右下角横坐标", integer},
               {"右下角纵坐标", integer}});
    c.command(2780, "平台办公对象画矩形", "e_oa_280", 0,
              {element,
               {"左上角横坐标", integer},
               {"左上角纵坐标", integer},
               {"右下角横坐标", integer},
               {"右下角纵坐标", integer}});
    c.command(2752, "平台办公对象画圆角矩形", "e_oa_252", 0,
              {element,
               {"左上角横坐标", integer},
               {"左上角纵坐标", integer},
               {"右下角横坐标", integer},
               {"右下角纵坐标", integer},
               {"圆角宽度", integer},
               {"圆角高度", integer}});
    c.command(2753, "平台办公对象画直线", "e_oa_253", 0,
              {element,
               {"起始点横坐标", integer},
               {"起始点纵坐标", integer},
               {"结束点横坐标", integer},
               {"结束点纵坐标", integer}});
    c.command(2754, "平台办公对象插入图片", "e_oa_254", 0,
              {element,
               {"左上角横坐标", integer},
               {"左上角纵坐标", integer},
               {"右下角横坐标", integer},
               {"右下角纵坐标", integer},
               {"图片文件名", string}});
    c.command(2755, "平台办公对象插入图表", "e_oa_255", boolean,
              {element,
               {"左", real},
               {"顶", real},
               {"名称", string},
               {"值", string},
               {"分组", integer},
               {"标题", string},
               {"类型", integer},
               {"示例文字", string}});
    c.command(2756, "平台办公对象置图表类型", "e_oa_256", 0,
              {element, {"图表名称", string}, {"类型", integer}});

    c.command(2639, "平台办公表格是否为表格", "e_oa_139", boolean, {table});
    c.command(2640, "平台办公表格取行数", "e_oa_140", integer, {table, {"表格名称", string}});
    c.command(2641, "平台办公表格取列数", "e_oa_141", integer, {table, {"表格名称", string}});
    c.command(2642, "平台办公表格取外观格式", "e_oa_142", integer, {table, {"表格名称", string}});
    c.command(2643, "平台办公表格置外观格式", "e_oa_143", 0,
              {table, {"表格名称", string}, {"欲设置的格式", integer}});
    c.command(2644, "平台办公表格取所在表格", "e_oa_144", string, {table, {"表元名称", string}});
    c.command(2660, "平台办公表格可否删除当前行", "e_oa_160", boolean, {table});
    c.command(2661, "平台办公表格可否删除当前列", "e_oa_161", boolean, {table});
    c.command(2662, "平台办公表格可否横向分割", "e_oa_162", boolean, {table});
    c.command(2663, "平台办公表格可否纵向分割", "e_oa_163", boolean, {table});
    c.command(2664, "平台办公表格可否向前插入行", "e_oa_164", boolean, {table});
    c.command(2665, "平台办公表格可否向后插入行", "e_oa_165", boolean, {table});
    c.command(2666, "平台办公表格可否向前插入列", "e_oa_166", boolean, {table});
    c.command(2667, "平台办公表格可否向后插入列", "e_oa_167", boolean, {table});
    c.command(2668, "平台办公表格可否横向合并", "e_oa_168", boolean, {table});
    c.command(2669, "平台办公表格可否纵向合并", "e_oa_169", boolean, {table});
    c.command(2670, "平台办公表格可否拆分单元格", "e_oa_170", boolean, {table});
    c.command(2671, "平台办公表格可否合并单元格", "e_oa_171", boolean, {table});
    c.command(2672, "平台办公表格可否各行等高", "e_oa_172", boolean, {table});
    c.command(2673, "平台办公表格可否各列等宽", "e_oa_173", boolean, {table});
    c.command(2645, "平台办公表格删除当前行", "e_oa_145", boolean, {table});
    c.command(2646, "平台办公表格删除当前列", "e_oa_146", boolean, {table});
    c.command(2647, "平台办公表格画表格线", "e_oa_147", 0, {table});
    c.command(2648, "平台办公表格擦除表格线", "e_oa_148", 0, {table});
    c.command(2649, "平台办公表格横向分割", "e_oa_149", 0, {table});
    c.command(2650, "平台办公表格纵向分割", "e_oa_150", 0, {table});
    c.command(2651, "平台办公表格横向合并", "e_oa_151", 0, {table});
    c.command(2652, "平台办公表格纵向合并", "e_oa_152", 0, {table});
    c.command(2653, "平台办公表格插入行", "e_oa_153", 0, {table, {"插入位置", integer}});
    c.command(2654, "平台办公表格插入列", "e_oa_154", 0, {table, {"插入位置", integer}});
    c.command(2702, "平台办公表格置行高", "e_oa_202", 0,
              {table, {"表格名称", string}, {"行号", integer}, {"行高", integer}});
    c.command(2703, "平台办公表格置列宽", "e_oa_203", 0,
              {table, {"表格名称", string}, {"列号", integer}, {"列宽", integer}});
    c.command(2655, "平台办公表格各行等高", "e_oa_155", 0, {table});
    c.command(2656, "平台办公表格各列等宽", "e_oa_156", 0, {table});
    c.command(2657, "平台办公表格排序", "e_oa_157", 0, {table});
    c.command(2658, "平台办公表格拆分单元格", "e_oa_158", 0, {table});
    c.command(2659, "平台办公表格合并单元格", "e_oa_159", 0, {table});
    c.command(2779, "平台办公表格是否已锁定", "e_oa_279", boolean, {table});
    c.command(2739, "平台办公表格取表格单元格文本", "e_oa_239", string,
              {table, {"表格名", string}, {"行号", integer}, {"列号", integer}});
    c.command(2674, "平台办公表格外观格式设置", "e_oa_174", 0, {table});
    c.command(2675, "平台办公表格添加候选别名", "e_oa_175", 0, {table, {"欲添加的别名", string}});
    c.command(2676, "平台办公表格删除所有别名", "e_oa_176", 0, {table});
    c.command(2677, "平台办公表格取所在行", "e_oa_177", integer, {table, {"单元格别名", string}});
    c.command(2678, "平台办公表格取所在列", "e_oa_178", integer, {table, {"单元格别名", string}});
    c.command(2679, "平台办公表格取单元格背景色", "e_oa_179", integer, {table, {"单元格别名", string}});
    c.command(2680, "平台办公表格取单元格数值", "e_oa_180", real, {table, {"单元格别名", string}});
    c.command(2681, "平台办公表格取单元格文本", "e_oa_181", string, {table, {"单元格别名", string}});
    c.command(2682, "平台办公表格取单元格批注", "e_oa_182", string, {table, {"单元格别名", string}});
    c.command(2683, "平台办公表格取单元格纵向对齐方式", "e_oa_183", integer,
              {table, {"单元格别名", string}});
    c.command(2684, "平台办公表格取已选择单元格数", "e_oa_184", integer, {table});
    c.command(2685, "平台办公表格取候选菜单文本", "e_oa_185", string, {table, {"单元格别名", string}});
    c.command(2686, "平台办公表格取单元格别名", "e_oa_186", string,
              {table, {"表格名称", string}, {"行号", integer}, {"列号", integer}});
    c.command(2687, "平台办公表格插入批注", "e_oa_187", 0, {table});
    c.command(2688, "平台办公表格置当前单元格线形", "e_oa_188", 0, {table, {"线条类型", integer}});
    c.command(2689, "平台办公表格置单元格字体", "e_oa_189", 0,
              {table, {"单元格别名", string}, {"文字字体", font}});
    c.command(2690, "平台办公表格置单元格背景色", "e_oa_190", boolean,
              {table, {"单元格别名", string}, {"颜色值", integer}});
    c.command(2691, "平台办公表格置单元格数值", "e_oa_191", 0,
              {table, {"单元格别名", string}, {"数值", real}});
    c.command(2692, "平台办公表格置单元格文本", "e_oa_192", 0,
              {table, {"单元格别名", string}, {"文本", string}});
    c.command(2693, "平台办公表格置单元格批注", "e_oa_193", boolean,
              {table, {"单元格别名", string}, {"批注文本", string}});
    c.command(2694, "平台办公表格置单元格文本颜色", "e_oa_194", boolean,
              {table, {"单元格别名", string}, {"文本颜色", integer}});
    c.command(2695, "平台办公表格置单元格图片", "e_oa_195", 0,
              {table, {"单元格别名", string}, {"图片文件全路径", string}});
    c.command(2696, "平台办公表格置单元格纵向对齐方式", "e_oa_196", boolean,
              {table, {"单元格别名", string}, {"对齐方式", integer}});
    c.command(2697, "平台办公表格置当前单元格横向对齐方式", "e_oa_197", 0, {table, {"对齐方式", integer}});
    c.command(2698, "平台办公表格置候选菜单文本", "e_oa_198", boolean,
              {table, {"单元格别名", string}, {"文本", string}});
    c.command(2740, "平台办公表格锁定单元格", "e_oa_240", boolean,
              {table, {"单元格名称", string}, {"是否锁定", boolean}});
    c.command(2699, "平台办公表格锁定当前单元格", "e_oa_199", 0, {table, {"是否锁定", boolean}});
    c.command(2700, "平台办公表格取单元格类型", "e_oa_200", integer, {table, {"单元格别名", string}});
    c.command(2701, "平台办公表格置单元格类型", "e_oa_201", 0,
              {table, {"单元格别名", string}, {"类型", integer}});
    c.command(2741, "平台办公表格置光标位置", "e_oa_241", 0,
              {table, {"表格名称", string}, {"行号", integer}, {"列号", integer}});
    c.command(2778, "平台办公表格可否填充", "e_oa_278", boolean, {table});
    c.command(2757, "平台办公表格填充", "e_oa_257", 0, {table, {"填充方式", integer}});
    c.command(2758, "平台办公表格填充表格", "e_oa_258", 0, {table});
    c.command(
        2783, "平台办公表格置单元格别名", "e_oa_283", boolean,
        {table, {"所在表格别名", string}, {"行号", integer}, {"列号", integer}, {"单元格别名", string}});
    c.command(
        2784, "平台办公表格置表格单元格文本", "e_oa_284", 0,
        {table, {"所在表格别名", string}, {"行号", integer}, {"列号", integer}, {"单元格文本", string}});

    c.command(2760, "平台办公修订取修订状态", "e_oa_260", boolean, {revision});
    c.command(2761, "平台办公修订置修订状态", "e_oa_261", 0, {revision, {"是否置为修订状态", boolean}});
    c.command(2762, "平台办公修订取插入修订色", "e_oa_262", integer, {revision, {"用户名", string}});
    c.command(2763, "平台办公修订置插入修订色", "e_oa_263", 0,
              {revision, {"用户名", string}, {"文字颜色", integer}});
    c.command(2764, "平台办公修订取删除修订色", "e_oa_264", integer, {revision, {"用户名", string}});
    c.command(2765, "平台办公修订置删除修订色", "e_oa_265", 0,
              {revision, {"用户名", string}, {"文字颜色", integer}});
    c.command(2766, "平台办公修订向后查找", "e_oa_266", 0, {revision});
    c.command(2767, "平台办公修订向前查找", "e_oa_267", 0, {revision});
    c.command(2768, "平台办公修订接受", "e_oa_268", 0, {revision});
    c.command(2769, "平台办公修订接受所有", "e_oa_269", 0, {revision});
    c.command(2770, "平台办公修订拒绝", "e_oa_270", 0, {revision});
    c.command(2771, "平台办公修订拒绝所有", "e_oa_271", 0, {revision});
    c.command(2772, "平台办公修订显示对话框", "e_oa_272", 0, {revision});
}
} // namespace e::catalog
