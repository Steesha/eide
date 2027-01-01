#include "catalog.hpp"

namespace e::catalog {
void addDataSource(Catalog &c) {
    while (c.types.size() < 47)
        c.types << Str{};
    constexpr Id any = 0x80000000, settings = 40;
    c.nativeRecords.insert(settings);
    c.nativeTypes[46] = "e_odbc_new";
    c.nativeComponents.insert(46);
    for (int i : {41, 42, 43, 44, 47})
        c.widgetTypes.insert(i);
    c.types[39] = "打印设置信息";
    c.typeEnglish[39] = "PrintInf";
    c.props[40] =
        QStringList{"纸张类型",     "纸张方向",     "左边距",         "上边距",       "右边距",
                    "下边距",       "页号位置",     "打印份数",       "首页打印页号", "是否打印到文件",
                    "打印文件名",   "自动填充",     "自动添加表格线", "奇偶页方式",   "打印范围方式",
                    "起始打印位置", "结束打印位置", "每页打印行数",   "打印缩放比"};
    c.propTypes[40] = QStringList{"整数型", "整数型", "整数型", "整数型", "整数型", "整数型", "整数型",
                                  "整数型", "整数型", "逻辑型", "文本型", "逻辑型", "逻辑型", "整数型",
                                  "整数型", "整数型", "整数型", "整数型", "整数型"};
    c.memberEnglish[40] = {{"上边距", "TopMargin"},
                           {"下边距", "BottomMargin"},
                           {"右边距", "RightMargin"},
                           {"奇偶页方式", "PageMode"},
                           {"左边距", "LeftMargin"},
                           {"打印份数", "PrintCopies"},
                           {"打印文件名", "FileName"},
                           {"打印缩放比", "Scale"},
                           {"打印范围方式", "RangeMode"},
                           {"是否打印到文件", "IsPrintIntoFile"},
                           {"每页打印行数", "LinesPrePage"},
                           {"纸张方向", "Orient"},
                           {"纸张类型", "Paper"},
                           {"结束打印位置", "End"},
                           {"自动填充", "AutoFill"},
                           {"自动添加表格线", "AutoAddLine"},
                           {"起始打印位置", "Begin"},
                           {"页号位置", "PageNum"},
                           {"首页打印页号", "FirstPageNum"}};
    c.types[40] = "表格";
    c.typeEnglish[40] = "Grid";
    c.props[41] = QStringList{"左边",         "顶边",         "宽度",        "高度",     "标记",
                              "可视",         "禁止",         "鼠标指针",    "数据源",   "表格线颜色",
                              "背景颜色",     "缩放比",       "允许选择块",  "显示标尺", "显示空表格线",
                              "禁止调整行高", "禁止调整列宽", "允许粘贴扩展"};
    c.propTypes[41] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型",
                                  "逻辑型", "字节集", "文本型", "整数型", "整数型", "整数型",
                                  "逻辑型", "逻辑型", "逻辑型", "逻辑型", "逻辑型", "逻辑型"};
    c.memberEnglish[41] = {{"允许粘贴扩展", "AutoExtend"},
                           {"允许选择块", "EnableSelection"},
                           {"可视", "visible"},
                           {"宽度", "width"},
                           {"左边", "left"},
                           {"数据源", "DataSource"},
                           {"显示标尺", "ShowRuler"},
                           {"显示空表格线", "ShowHide"},
                           {"标记", "tag"},
                           {"禁止", "disable"},
                           {"禁止调整列宽", "DisableResizeCol"},
                           {"禁止调整行高", "DisableResizeRow"},
                           {"缩放比", "Scale"},
                           {"背景颜色", "BackColor"},
                           {"表格线颜色", "LineColor"},
                           {"顶边", "top"},
                           {"高度", "height"},
                           {"鼠标指针", "MousePointer"}};
    c.events[41] = QStringList{"光标位置改变", "选择行列数改变", "内容被改变",
                               "行高被改变",   "列宽被改变",     "尺寸被扩展"};
    c.eventSignatures[41]["内容被改变"] = {
        "", {"行号, 整数型", "列号, 整数型", "行数, 整数型", "列数, 整数型"}};
    c.eventSignatures[41]["列宽被改变"] = {"", {"列号, 整数型"}};
    c.eventSignatures[41]["行高被改变"] = {"", {"行号, 整数型"}};
    c.types[41] = "数据源";
    c.typeEnglish[41] = "DataSrc";
    c.props[42] = QStringList{"左边", "顶边",     "宽度",       "高度", "标记",     "可视",
                              "禁止", "鼠标指针", "数据提供者", "只读", "允许添加", "允许删除"};
    c.propTypes[42] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型",
                                  "逻辑型", "字节集", "文本型", "逻辑型", "逻辑型", "逻辑型"};
    c.memberEnglish[42] = {{"允许删除", "AllowDelete"},
                           {"允许添加", "AllowAppend"},
                           {"只读", "ReadOnly"},
                           {"可视", "visible"},
                           {"宽度", "width"},
                           {"左边", "left"},
                           {"数据提供者", "DataProvider"},
                           {"标记", "tag"},
                           {"禁止", "disable"},
                           {"顶边", "top"},
                           {"高度", "height"},
                           {"鼠标指针", "MousePointer"}};
    c.events[42] = QStringList{"当前记录改变", "添加记录", "删除记录"};
    c.types[42] = "通用提供者";
    c.typeEnglish[42] = "NProvider";
    c.props[43] = QStringList{"左边", "顶边", "宽度",     "高度",     "标记",
                              "可视", "禁止", "鼠标指针", "初始行数", "初始列数"};
    c.propTypes[43] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型",
                                  "逻辑型", "逻辑型", "字节集", "整数型", "整数型"};
    c.memberEnglish[43] = {{"初始列数", "Cols"},        {"初始行数", "Lines"}, {"可视", "visible"},
                           {"宽度", "width"},           {"左边", "left"},      {"标记", "tag"},
                           {"禁止", "disable"},         {"顶边", "top"},       {"高度", "height"},
                           {"鼠标指针", "MousePointer"}};
    c.types[43] = "数据库提供者";
    c.typeEnglish[43] = "DBProvider";
    c.props[44] = QStringList{"左边", "顶边",     "宽度",         "高度",           "标记",      "可视",
                              "禁止", "鼠标指针", "数据库文件名", "字节集字段处理", "数据库密码"};
    c.propTypes[44] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型",
                                  "逻辑型", "字节集", "文本型", "整数型", "文本型"};
    c.memberEnglish[44] = {{"可视", "visible"}, {"字节集字段处理", "BinMode"}, {"宽度", "width"},
                           {"左边", "left"},    {"数据库密码", "Password"},    {"数据库文件名", "dbfile"},
                           {"标记", "tag"},     {"禁止", "disable"},           {"顶边", "top"},
                           {"高度", "height"},  {"鼠标指针", "MousePointer"}};
    c.types[45] = "外部数据库";
    c.typeEnglish[45] = "ODBCDB";
    c.types[46] = "外部数据提供者";
    c.typeEnglish[46] = "ODBCProvider";
    c.props[47] = QStringList{"左边", "顶边", "宽度",     "高度",     "标记",
                              "可视", "禁止", "鼠标指针", "连接文本", "查询SQL"};
    c.propTypes[47] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型",
                                  "逻辑型", "逻辑型", "字节集", "文本型", "文本型"};
    c.memberEnglish[47] = {{"可视", "visible"},         {"宽度", "width"}, {"左边", "left"},
                           {"查询SQL", "sql"},          {"标记", "tag"},   {"禁止", "disable"},
                           {"连接文本", "connect"},     {"顶边", "top"},   {"高度", "height"},
                           {"鼠标指针", "MousePointer"}};
    auto method = [&](int owner, int op, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> params = {}) {
        c.method(owner, op, name, nullptr, result, params);
        c.signatures[op].english = alias;
        if (owner == 46)
            c.nativeSymbols[op] = "e_odbc_" + Str::number(op);
    };
    method(42, 456, "到首记录", "GoTop", 0);
    method(42, 457, "到尾记录", "GoBottom", 0);
    method(42, 458, "跳过", "skip", 0, {{"欲跳过的记录数", integer, optional}});
    method(42, 459, "跳到", "goto", 0, {{"欲跳到的记录号", integer}});
    method(42, 460, "取记录号", "RecNO", integer);
    method(42, 461, "取表头行数", "GetFixedRowCount", integer);
    method(42, 462, "置表头行数", "SetFixedRowCount", 0, {{"表头行数", integer, optional}});
    method(42, 463, "取表头列数", "GetFixedColCount", integer);
    method(42, 464, "置表头列数", "SetFixedColCount", 0, {{"表头列数", integer, optional}});
    method(42, 465, "取行高", "GetRowHeight", integer, {{"行号", integer}});
    method(42, 466, "置行高", "SetRowHeight", 0,
           {{"行号", integer}, {"行数", integer, optional}, {"高度", integer}});
    method(42, 467, "取列宽", "GetColWidth", integer, {{"列号", integer}});
    method(42, 468, "置列宽", "SetColWidth", 0,
           {{"列号", integer}, {"列数", integer, optional}, {"宽度", integer}});
    method(42, 469, "取类型", "GetType", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 470, "置类型", "SetType", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"类型", integer, optional}});
    method(42, 471, "取文本色", "GetTextColor", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 472, "置文本色", "SetTextColor", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"文本颜色", integer, optional}});
    method(42, 473, "取背景色", "GetBackground", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 474, "置背景色", "SetBackground", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"背景颜色", integer, optional}});
    method(42, 475, "取字体名", "GetFontName", string, {{"行号", integer}, {"列号", integer}});
    method(42, 476, "置字体名", "SetFontName", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"字体名称", string, optional}});
    method(42, 477, "取字体尺寸", "GetFontSize", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 478, "置字体尺寸", "SetFontSize", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"字体尺寸", integer, optional}});
    method(42, 479, "取字体属性", "GetFontAttr", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 480, "置字体属性", "SetFontAttr", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"字体属性", integer, optional}});
    method(42, 481, "取边距", "GetExtra", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 482, "置边距", "SetExtra", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"边距", integer, optional}});
    method(42, 483, "取文本输入格式", "GetInputType", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 484, "置文本输入格式", "SetInputType", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"输入格式", integer, optional}});
    method(42, 485, "取对齐方式", "GetAlignMode", integer, {{"行号", integer}, {"列号", integer}});
    method(42, 486, "置对齐方式", "SetAlignMode", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"对齐方式", integer, optional}});
    method(42, 487, "取密码方式", "GetPwdMode", boolean, {{"行号", integer}, {"列号", integer}});
    method(42, 488, "置密码方式", "SetPwdMode", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"设置值", boolean}});
    method(42, 489, "取文本", "GetText", string, {{"行号", integer}, {"列号", integer}});
    method(42, 490, "置文本", "SetText", 0,
           {{"行号", integer}, {"列号", integer}, {"文本或图片文件名", string}});
    method(42, 491, "取数据", "GetData", binary, {{"行号", integer}, {"列号", integer}});
    method(42, 492, "置数据", "SetData", 0, {{"行号", integer}, {"列号", integer}, {"数据", binary}});
    method(
        42, 493, "合并", "Cmb", 0,
        {{"行号", integer}, {"列号", integer}, {"行数", integer, optional}, {"列数", integer, optional}});
    method(42, 494, "分解", "Split", 0, {{"行号", integer}, {"列号", integer}});
    method(42, 495, "是否被合并", "HasCmb", boolean,
           {{"行号", integer}, {"列号", integer}, {"周边单元格", integer}});
    method(42, 496, "加线条", "AddLine", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"线条类型", integer, optional}});
    method(42, 497, "删线条", "RemoveLine", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"线条类型", integer, optional}});
    method(42, 498, "是否有线条", "HasLine", boolean,
           {{"行号", integer}, {"列号", integer}, {"线条类型", integer}});
    method(
        42, 499, "清除", "EmptyCell", 0,
        {{"行号", integer}, {"列号", integer}, {"行数", integer, optional}, {"列数", integer, optional}});
    method(42, 500, "置初始属性", "SetInitData", 0,
           {{"类型", integer, optional},
            {"文本颜色", integer, optional},
            {"背景颜色", integer, optional},
            {"字体名称", string, optional},
            {"字体尺寸", integer, optional},
            {"字体属性", integer, optional},
            {"边距", integer, optional},
            {"对齐方式", integer, optional},
            {"输入格式", integer, optional},
            {"添加边框线", boolean, optional}});
    method(42, 501, "初始尺寸", "InitSize", boolean,
           {{"行数", integer, optional}, {"列数", integer, optional}});
    method(42, 502, "取行数", "GetRowCount", integer);
    method(42, 503, "取列数", "GetColCount", integer);
    method(42, 504, "插入行", "InsertRow", boolean, {{"行号", integer}, {"行数", integer, optional}});
    method(42, 505, "添加行", "AppendRow", boolean, {{"行数", integer, optional}});
    method(42, 506, "删除行", "RemoveRow", boolean, {{"行号", integer}, {"行数", integer, optional}});
    method(42, 507, "插入列", "InsertCol", boolean, {{"列号", integer}, {"列数", integer, optional}});
    method(42, 508, "删除列", "RemoveCol", boolean, {{"列号", integer}, {"列数", integer, optional}});
    method(
        42, 509, "添加", "Append", boolean,
        {{"数据源或数据提供者", any}, {"首行行号", integer, optional}, {"欲添加行数", integer, optional}});
    method(42, 510, "存到字节集", "SaveDS", binary);
    method(42, 511, "从字节集读", "LoadDS", boolean, {{"数据源数据", binary}});
    method(42, 512, "存到文件", "SaveDSFile", boolean, {{"数据源数据文件名", string}});
    method(42, 513, "从文件读", "LoadDSFile", boolean, {{"数据源数据文件名", string}});
    method(
        42, 514, "单元格到字节集", "SaveDSCell", binary,
        {{"行号", integer}, {"列号", integer}, {"行数", integer, optional}, {"列数", integer, optional}});
    method(42, 515, "字节集到单元格", "LoadDSCell", boolean,
           {{"行号", integer}, {"列号", integer}, {"单元格数据", binary}, {"自动扩展", boolean, optional}});
    method(42, 516, "单元格到文件", "SaveDSCellFile", boolean,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"数据源数据文件名", string}});
    method(42, 517, "文件到单元格", "LoadDSCellFile", boolean,
           {{"行号", integer},
            {"列号", integer},
            {"单元格数据文件名", string},
            {"自动扩展", boolean, optional}});
    method(42, 518, "刷新", "Refrush", 0);
    method(42, 519, "保存更改", "SaveChange", 0);
    method(42, 520, "打印设置", "SetupPrinter", boolean);
    method(42, 521, "取打印设置", "GetPrintInf", settings);
    method(42, 522, "置打印设置", "SetPrintInf", boolean, {{"打印设置信息", settings}});
    method(42, 523, "取打印页宽", "GetPageWidth", integer);
    method(42, 524, "取打印页高", "GetPageHeight", integer);
    method(42, 575, "取只读方式", "GetReadOnly", boolean, {{"行号", integer}, {"列号", integer}});
    method(42, 576, "置只读方式", "SetReadOnly", 0,
           {{"行号", integer},
            {"列号", integer},
            {"行数", integer, optional},
            {"列数", integer, optional},
            {"设置值", boolean}});
    method(41, 525, "置光标", "SetCaret", 0, {{"行号", integer}, {"列号", integer}});
    method(
        41, 526, "选择", "Select", 0,
        {{"行号", integer}, {"列号", integer}, {"行数", integer, optional}, {"列数", integer, optional}});
    method(41, 527, "全部选择", "SelectAll", 0);
    method(41, 528, "取光标行号", "CaretRow", integer);
    method(41, 529, "取光标列号", "CaretCol", integer);
    method(41, 530, "取选择行数", "SelectRows", integer);
    method(41, 531, "取选择列数", "SelectCols", integer);
    method(41, 532, "等宽缩放", "InWin", 0);
    method(41, 533, "全部复制", "CopyAll", 0);
    method(
        41, 534, "复制", "Copy", 0,
        {{"行号", integer}, {"列号", integer}, {"行数", integer, optional}, {"列数", integer, optional}});
    method(41, 535, "粘贴到光标处", "PasteToCaret", 0);
    method(41, 536, "粘贴", "Paste", 0, {{"行号", integer}, {"列号", integer}});
    method(41, 537, "打印", "Print", string,
           {{"是否显示进度框", boolean, optional}, {"打印作业标题", string, optional}});
    method(41, 538, "打印预览", "PrintPreview", 0);
    method(46, 539, "打开", "open", boolean,
           {{"ODBC数据源连接文本", string, optional},
            {"是否只读", boolean, optional},
            {"不显示ODBC连接对话框", boolean, optional}});
    method(46, 540, "关闭", "close", 0);
    method(46, 541, "取连接文本", "GetConnect", string);
    method(46, 542, "启动事务", "BeginTrans", boolean);
    method(46, 543, "回滚事务", "RollbackTrans", 0);
    method(46, 544, "提交事务", "CommitTrans", 0);
    method(46, 545, "查询", "query", integer, {{"查询类SQL语句", string}});
    method(46, 546, "重新查询", "Requery", boolean, {{"记录集句柄", integer}});
    method(46, 547, "关闭记录集", "CloseRecordset", 0, {{"记录集句柄", integer, optional}});
    method(46, 548, "首记录前", "bof", boolean, {{"记录集句柄", integer}});
    method(46, 549, "尾记录后", "eof", boolean, {{"记录集句柄", integer}});
    method(46, 550, "到首记录", "GoTop", 0, {{"记录集句柄", integer}});
    method(46, 551, "到尾记录", "GoBottom", 0, {{"记录集句柄", integer}});
    method(46, 552, "到前一记录", "GoPrev", 0, {{"记录集句柄", integer}});
    method(46, 553, "到后一记录", "GoNext", 0, {{"记录集句柄", integer}});
    method(46, 554, "读", "r", any, {{"记录集句柄", integer}, {"字段名称或位置", any, tagged}});
    method(46, 555, "执行", "ExecuteSql", boolean,
           {{"非查询类SQL语句", string}, {"文本或字节集", any, optional | tagged | 64}});
    method(46, 573, "打开MDB数据库", "OpenMDB", boolean,
           {{"MDB数据库文件名", string},
            {"用户名", string, optional},
            {"密码", string, optional},
            {"是否只读", boolean, optional},
            {"不显示ODBC连接对话框", boolean, optional}});
    method(46, 574, "打开SQL数据库", "OpenSqlServerDB", boolean,
           {{"服务器名称", string},
            {"用户名", string, optional},
            {"密码", string, optional},
            {"数据库名称", string, optional},
            {"是否只读", boolean, optional},
            {"不显示ODBC连接对话框", boolean, optional}});
    c.signatures[555].variadic = true;
    c.signatures[555].abi->flags |= 32;
    c.help[539] =
        "本地 SQLite 可用 :memory:、QSQLITE:路径 或 Driver={SQLite3 ODBC Driver};Database=路径。前两种写法是原生扩展，原版 Windows 需要配置 ODBC。其它 ODBC 连接请显式指定 QODBC:、Driver 或 DSN，并安装对应驱动。";
    c.help[554] =
        "按字段名或从 1 开始的位置读取。按声明类型返回数据，BIGINT、NUMERIC、DECIMAL 返回文本，找不到字段时返回空文本。";
    c.help[555] = "执行一条无结果集的命令。每个问号对应一个文本或字节集参数，按顺序传入。";
}
} // namespace e::catalog
