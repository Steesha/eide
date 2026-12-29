#include "catalog.hpp"

namespace e::catalog {
Library figuresLibrary() {
    Catalog c("Figures","{A00037C3-C1F8-4ae7-A724-475B2314045E}","自定义图形支持库",2,0,120);
    constexpr Id iface=6,figureType=7,any=0x80000000,font=0x10004;
    c.types<<"图形窗口"<<"图形"<<Str{}<<Str{}<<Str{}<<"图形操作接口"<<"图形类型";
    c.typeEnglish={{0,"FigureWindow"},{1,"Figure"},{5,"FigureInterface"},{6,"FigureType"}};
    c.widgetTypes={1,2};
    c.nativeTypes[iface]="e_figure_graphics";
    auto property=[&](int owner,const char *name,const char *alias,const char *type="整数型") {
        c.props[owner]<<name;
        c.propTypes[owner]<<type;
        c.memberEnglish[owner][name]=alias;
    };
    for(int i:{1,2}) {
        property(i,"左边","left");
        property(i,"顶边","top");
        property(i,"宽度","width");
        property(i,"高度","height");
        property(i,"标记","tag","文本型");
        property(i,"可视","visible","逻辑型");
        property(i,"禁止","disable","逻辑型");
        property(i,"鼠标指针","MousePointer","字节集");
    }
    property(1,"文档属性","DocProperties","字节集");
    property(1,"文档索引","DocIndex");
    property(1,"文档个数","DocCount");
    property(1,"图形个数","DocCount");
    property(1,"背景颜色","BackColor");
    property(1,"边框","Border");
    property(1,"允许滚动","AllowScroll","逻辑型");
    property(1,"显示比例","Rate");
    property(1,"允许编辑","AllowEdit","逻辑型");
    property(1,"允许编辑文本","AllowEditText","逻辑型");
    property(1,"允许右键菜单","AllowContextMenu","逻辑型");
    property(2,"类型","Kind");
    property(2,"基本属性","Properties","字节集");
    property(2,"底色","BackColor");
    for(int i=0;i<10;++i) {c.props[iface]<<Str{};c.propTypes[iface]<<Str{};}
    c.events[1]=QStringList{"图形鼠标位置被移动","图形鼠标进入","图形鼠标离开","图形鼠标左键被单击","图形鼠标左键被放开"};
    for(const auto &event:c.events[1]) c.eventSignatures[1][event]={"",{"图形索引, 整数型"}};
    c.events[2]<<Str{}; // The hidden slot occupies ordinal zero in the SDK.
    c.eventSignatures[2][Str{}]={"",{"参数1, 文本型"}};

    c.constants=Str("顶边对齐 底边对齐 左边对齐 右边对齐 等宽 等高 上移 下移 左移 右移 底边上移 底边下移 右边左移 右边右移 水平翻转 垂直翻转").split(' ');
    for(int i=0;i<c.constants.size();++i) c.constantValues[c.constants[i]]=i<6?i+1:i<14?i-5:i-13;
    c.enumOrder[figureType]=Str(
        "自定义 简单文本框 曲线 矩形 平形四边形 梯形 菱形 圆角矩形 "
        "八边形 等腰三角形 右三角 椭圆 六边形 十字形 正五边形 圆柱形 "
        "圆锥形 立方体 棱台 折角形 笑脸 同心圆 禁止符 闪电形 "
        "缺角矩形 弧 饼 弦 尺寸线 过程 可选过程 决策 "
        "数据 预定义过程 内部存贮 文档 多文档 终止 准备 人工输入 "
        "人工操作 联系 离页连接符 卡片 资料带 汇总连接 或者 对照 "
        "排序 摘录 合并 库存数据 延期 顺序访问存贮器 磁盘 直接访问存贮器 "
        "显示 矩形标注 圆角矩形标注 爆炸形1 爆炸形2 十字星 五角星 八角星 "
        "左箭头 右箭头 上箭头 下箭头 左右箭头 上下箭头 十字箭头 丁字箭头 "
        "圆角右箭头 直角上箭头 虚尾箭头 燕尾箭头 五边形箭头 燕尾 斜线 横线 "
        "竖线 左箭头横线 右箭头横线 双向箭头横线 上箭头竖线 下箭头竖线 双向箭头竖线 左上直角线 "
        "左下直角线 右上直角线 右下直角线 左上箭头直角线 左下箭头直角线 右上箭头直角线 右下箭头直角线 左上箭头横环线 "
        "左下箭头横环线 右上箭头横环线 右下箭头横环线 左上箭头竖环线 左下箭头竖环线 右上箭头竖环线 右下箭头竖环线 左上箭头横折线 "
        "左下箭头横折线 右上箭头横折线 右下箭头横折线 左上箭头竖折线 左下箭头竖折线 右上箭头竖折线 右下箭头竖折线").split(' ');
    const auto &shapes=c.enumOrder[figureType];
    for(int i=0;i<shapes.size();++i) c.enums[figureType][shapes[i]]=i;

    auto method=[&](int op,const char *name,const char *alias,const char *symbol,Id result=0,
                    std::initializer_list<Parameter> args={},const char *help="") {
        c.method(op<40?1:op<60?2:iface,op,name,symbol,result,args,op==29 || op==30,help);
        c.signatures[op].english=alias;
    };
    method(20,"加入文档","AddDocument",nullptr,integer,{{"文档名称",string,optional},{"文档索引",integer,optional}},
           "返回新增文档的索引，失败返回 -1。文档和图形的索引从 0 开始。");
    method(22,"删除文档","DeleteDocument",nullptr,boolean,{{"欲删除的文档索引",integer}});
    method(25,"取操作接口","GetFigureInterface",nullptr,iface,{{"图形索引",integer,64}},
           "指定当前文档中的图形索引或索引数组。写入会更新所有指定图形，读取取第一个图形的属性。");
    method(26,"加入图形","AddFigure",nullptr,integer,{{"图形类型",figureType,optional}},"默认为矩形。添加失败返回 -1。");
    method(27,"取实际宽度","GetRealWidth",nullptr,integer,{},"以 0.1 毫米为单位。");
    method(28,"取实际高度","GetRealHeight",nullptr,integer,{},"以 0.1 毫米为单位。");
    method(29,"取所有图形索引","GetAllComIndex",nullptr,integer);
    method(30,"取选中图形索引","GetPickedComIndex",nullptr,integer);
    method(39,"刷新显示","UpdateWindow",nullptr);
    method(40,"取图形接口","GetFigureInterface",nullptr,iface);
    method(41,"刷新显示","UpdateWindow",nullptr);

    constexpr Id in=optional|presence,out=optional|ref;
    auto drawRect=std::initializer_list<Parameter>{{"左边",integer,in},{"底边",integer,in},{"宽度",integer,in},{"高度",integer,in}};
    auto readRect=std::initializer_list<Parameter>{{"左边",integer,out},{"顶边",integer,out},{"宽度",integer,out},{"高度",integer,out}};
    method(64,"刷新显示","UpdateCom","e_figure_refresh");
    method(65,"置位置和大小","SetRectMM","e_figure_set_mm",boolean,drawRect,"单位为 0.1 毫米，省略参数时保留原值。");
    method(66,"取位置和大小","GetRectMM","e_figure_get_mm",boolean,readRect,"单位为 0.1 毫米。");
    method(67,"移动","SetRectPixel","e_figure_set_px",boolean,drawRect,"单位为像素，省略参数时保留原值。");
    method(68,"取图形区域","GetRectPixel","e_figure_get_px",boolean,readRect,"单位为像素。");
    method(69,"置边线","SetLine","e_figure_set_line",boolean,{{"线的类型",integer,in},{"线的颜色",integer,in},{"线的宽度",integer,in}},
           "类型 0 隐藏，1 圆头，2 方头，3 虚线，4 点线，5 点划，6 双点划。宽度以磅为单位，0 表示一个像素。");
    method(70,"取边线","GetLine","e_figure_get_line",boolean,{{"线的类型",integer,out},{"线的颜色",integer,out},{"线的宽度",integer,out}});
    method(71,"置文本对齐方式","SetTextAlign","e_figure_set_align",boolean,{{"水平对齐方式",integer,in},{"垂直对齐方式",integer,in}});
    method(72,"取文本对齐方式","GetTextAlign","e_figure_get_align",boolean,{{"水平对齐方式",integer,out},{"垂直对齐方式",integer,out}});
    method(73,"置文本","SetText","e_figure_set_text",boolean,{{"文本",string}});
    method(74,"取文本","GetText","e_figure_get_text",string);
    method(75,"置文本字体","","e_figure_font",boolean,{{"字体",font,optional},{"文本颜色",integer,in}});
    c.signatures[75].args[0]="[字体 字体]";
    method(76,"置文本字体属性","SetFontProperty","e_figure_set_font",boolean,{{"字体名称",string,optional},{"字体大小",integer,in},
           {"文本颜色",integer,in},{"加粗",boolean,in},{"倾斜",boolean,in},{"下划线",boolean,in},{"删除线",boolean,in}});
    method(77,"取文本字体属性","GetFont","e_figure_get_font",boolean,{{"字体名称",string,out},{"字体大小",integer,out},
           {"文本颜色",integer,out},{"加粗",boolean,out},{"倾斜",boolean,out},{"下划线",boolean,out},{"删除线",boolean,out}});
    method(78,"置旋转角度","SetAngle","e_figure_set_angle",boolean,{{"角度",integer,in}},"每单位为 0.1 度。");
    method(79,"取旋转角度","GetAngle","e_figure_get_angle",boolean,{{"角度",integer,out}});
    method(80,"置阴影","SetShadow","e_figure_set_shadow",boolean,{{"阴影方向",integer,in},{"阴影颜色",integer,in},{"阴影宽度",integer,in}},
           "0 无阴影，1 从左上开始顺时针依次至 8 正左。");
    method(81,"取阴影","GetShadow","e_figure_get_shadow",boolean,{{"阴影方向",integer,out},{"阴影颜色",integer,out},{"阴影宽度",integer,out}});
    method(82,"置填充风格","SetFillType","e_figure_style",boolean,{{"填充风格",integer,in}},"0 默认，1 颜色，2 底纹，3 底图，4 透明。");
    method(83,"置填充底纹类型","SetFillBrushType","e_figure_pattern",boolean,{{"底纹类型",integer,in}},"可指定底纹编号 0 到 53。");
    method(84,"置填充色","SetFillColor","e_figure_color",boolean,{{"填充色",integer,in},{"底纹背景色",integer,in}});
    method(85,"置填充图片","SetFillPic","e_figure_image",boolean,{{"图片填充类型",integer,in},{"图片文件名或图片数据",any,optional|textOrBinary}},
           "0 拉伸，1 到 9 为九宫格位置，10 平铺，11 等比平铺，12 等比居中。");
    method(86,"取填充属性","GetFill","e_figure_get_fill",boolean,{{"填充风格",integer,out},{"填充颜色",integer,out},
           {"底纹类型",integer,out},{"底纹背景颜色",integer,out},{"底图填充类型",integer,out}});
    method(96,"置图形类型","SetFigureType","e_figure_set_type",boolean,{{"图形类型",figureType}});
    method(97,"取图形类型","GetFigureType","e_figure_get_type",integer,{},"组合图形返回 -1。");
    method(98,"置自定义图形","SetDrawData","e_figure_set_path",boolean,{{"绘图数据",binary}},
           "读取自定义矢量路径。若数据无法解析，保留原图形并返回假。");
    method(99,"取绘图数据","GetDrawData","e_figure_get_path",binary);
    method(102,"刷新","Refresh","e_figure_refresh");
    method(103,"选中","Pick","e_figure_select");
    method(104,"是否已选中","IsPicked","e_figure_selected",boolean);
    method(105,"复制","Copy","e_figure_copy");
    method(106,"粘贴","Paste","e_figure_paste");
    method(107,"删除","Delete","e_figure_delete");
    method(108,"剪切","Cut","e_figure_cut");
    method(109,"锁定","Lock","e_figure_lock");
    method(110,"取消锁定","Unlock","e_figure_unlock");
    method(111,"调整层次","ZOrder","e_figure_order",0,{{"欲调整到的层次",integer}});
    method(112,"排列","Align","e_figure_align",0,{{"排列方式",integer}});
    method(113,"微调","Position","e_figure_nudge",0,{{"调整方式",integer}});
    method(114,"翻转","Overturn","e_figure_flip",0,{{"翻转方式",integer}});
    method(115,"跳转","Jump","e_figure_jump");
    method(116,"组合","Group","e_figure_group");
    method(117,"分解","UnGroup","e_figure_ungroup");
    return c;
}
} // namespace e::catalog
