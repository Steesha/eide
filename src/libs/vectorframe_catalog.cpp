#include "catalog.hpp"

namespace e::catalog {
Library vectorframeLibrary() {
    Catalog c("EVectorAFrame","730FA7B73AAB409a8554F9553CF2DD87","矢量动画框",2,0,125);
    c.types<<"矢量动画框"<<"精灵"<<"帧"<<"层"<<"矢量图形"<<"矢量编辑框"<<"矢量按钮"<<"矢量声音"<<"矢量组件类型";
    c.typeEnglish={{0,"VectorAnimationFrame"},{1,"Sprite"},{2,"Frame"},{3,"Layer"},{4,"Shape"},
                   {5,"EditText"},{6,"Button"},{7,"Sound"},{8,"VectorElementType"}};
    c.widgetTypes.insert(1);
    c.nativeTypes={{2,"e_vec_sprite"},{3,"e_vec_frame"},{4,"e_vec_layer"},{5,"e_vec_shape"},
                   {6,"e_vec_edit"},{7,"e_vec_button"},{8,"e_vec_sound"}};
    for(int i:{2,5,6,7,8}) {c.props[i]<<Str{};c.propTypes[i]<<Str{};}
    auto property=[&](const char *name,const char *alias,const char *type="整数型") {
        c.props[1]<<name;
        c.propTypes[1]<<type;
        c.memberEnglish[1][name]=alias;
    };
    property("左边","left");
    property("顶边","top");
    property("宽度","width");
    property("高度","height");
    property("标记","tag","文本型");
    property("可视","visible","逻辑型");
    property("禁止","disable","逻辑型");
    property("鼠标指针","MousePointer","字节集");
    property("动画文件名","AnimationData","文本型");
    property("时钟周期","TimerCycle");

    auto event=[&](const char *name,QStringList args) {
        c.events[1]<<name;
        c.eventSignatures[1][name]={"逻辑型",args};
    };
    QStringList mouse{"横向位置, 整数型","纵向位置, 整数型","功能键状态, 整数型","矢量组件类型, 矢量组件类型",
                      "矢量组件索引, 整数型","矢量组件名称, 文本型"};
    event("组件鼠标左键被按下",mouse);
    event("组件鼠标左键被放开",mouse);
    event("组件鼠标左键被双击",mouse);
    event("组件鼠标右键被按下",mouse);
    event("组件鼠标右键被放开",mouse);
    event("组件鼠标滚轮被滚动",{"滚动距离, 整数型","功能键状态, 整数型"});
    event("组件鼠标被移动",mouse);
    event("组件鼠标进入",mouse.mid(2));
    event("组件鼠标离开",mouse.mid(2));
    event("组件获得焦点",mouse.mid(3));
    event("组件失去焦点",mouse.mid(3));
    event("组件按下某键",{"键代码, 整数型","功能键状态, 整数型","矢量组件索引, 整数型","矢量组件名称, 文本型"});
    event("组件放开某键",{"键代码, 整数型","功能键状态, 整数型","矢量组件索引, 整数型","矢量组件名称, 文本型"});
    event("组件字符输入",{"字符代码, 整数型","矢量组件索引, 整数型","矢量组件名称, 文本型"});
    event("一帧被加载后",{"精灵索引, 整数型","帧索引, 整数型"});
    c.enumOrder[9]=QStringList{"矢量精灵","矢量按钮","矢量图形","矢量编辑框"};
    c.memberEnglish[9]={{"矢量精灵","VectorElementSprite"},{"矢量按钮","VectorElementButton"},
                        {"矢量图形","VectorElementShape"},{"矢量编辑框","VectorElementEditText"}};
    for(int i=0;i<4;++i) c.enums[9][c.enumOrder[9][i]]=i+1;

    constexpr Id single=0x80000501,any=0x80000000;
    c.command(0,"转换为易动画","e_vec_convert",string,{{"源数据",binary},{"目的数据",binary,ref}},
              "将无脚本 SWF 转为 EVA。成功返回空文本，失败返回错误说明。");
    c.signatures[0].english="SWF_To_EVA";
    auto method=[&](int owner,int op,const char *name,const char *alias,const char *symbol,Id result=0,
                    std::initializer_list<Parameter> args={},const char *help="") {
        c.method(owner,op,name,symbol,result,args,false,help);
        c.signatures[op].english=alias;
        if(op<34) for(int type:{5,6,7,8}) if(type!=8 || op==1) c.members[type]<<op;
    };
    method(2,1,"取索引","GetID","e_vec_get_id",integer,{},"返回元件索引，根精灵为 -1。");
    method(2,2,"取名称","GetName","e_vec_get_name",string);
    method(2,3,"置名称","SetName","e_vec_set_name",boolean,{{"名称",string}});
    method(2,4,"取横向位置","GetX","e_vec_get_x",integer);
    method(2,5,"置横向位置","SetX","e_vec_set_x",boolean,{{"横向位置",integer},{"是否重画",boolean,optional|presence}});
    method(2,6,"取纵向位置","GetY","e_vec_get_y",integer);
    method(2,7,"置纵向位置","SetY","e_vec_set_y",boolean,{{"纵向位置",integer},{"是否重画",boolean,optional|presence}});
    method(2,8,"取宽度","GetWidth","e_vec_get_width",integer);
    method(2,9,"置宽度","SetWidth","e_vec_set_width",boolean,{{"宽度",integer},{"是否重画",boolean,optional|presence}});
    method(2,10,"取高度","GetHeight","e_vec_get_height",integer);
    method(2,11,"置高度","SetHeight","e_vec_set_height",boolean,{{"高度",integer},{"是否重画",boolean,optional|presence}});
    method(2,12,"取是否可视","GetVisible","e_vec_get_visible",boolean);
    method(2,13,"置可视","SetVisible","e_vec_set_visible",boolean,{{"是否可视",boolean,optional|presence},{"是否重画",boolean,optional|presence}});
    method(2,14,"取横向缩放比例","GetXScale","e_vec_get_x_scale",integer);
    method(2,15,"置横向缩放比例","SetXScale","e_vec_set_x_scale",boolean,{{"横向缩放比例",integer},{"是否重画",boolean,optional|presence}},"以百分比表示。省略是否重画时按真处理。");
    method(2,16,"取纵向缩放比例","GetYScale","e_vec_get_y_scale",integer);
    method(2,17,"置纵向缩放比例","SetYScale","e_vec_set_y_scale",boolean,{{"纵向缩放比例",integer},{"是否重画",boolean,optional|presence}},"以百分比表示。省略是否重画时按真处理。");
    method(2,18,"取旋转角度","GetRotate","e_vec_get_rotate",single);
    method(2,19,"置旋转角度","SetRotate","e_vec_set_rotate",boolean,{{"旋转角度",single},{"是否重画",boolean,optional|presence}},"仅矢量图形可旋转，角度以度为单位。");
    method(2,20,"取透明度","GetAlpha","e_vec_get_alpha",integer);
    method(2,21,"置透明度","SetAlpha","e_vec_set_alpha",boolean,{{"透明度",integer},{"是否重画",boolean,optional|presence}},"百分比范围为 0 到 100，不适用于矢量编辑框。");
    method(2,28,"是否有效","IsValid","e_vec_is_valid",boolean);
    method(1,34,"取根精灵","GetRootSprite",nullptr,2);
    method(1,35,"取精灵","GetSprite",nullptr,2,{{"标识",any}},"可按实例名称或索引查找。");
    method(1,36,"取图形","GetShape",nullptr,5,{{"标识",any}});
    method(1,37,"取编辑框","GetEditText",nullptr,6,{{"标识",any}});
    method(1,38,"取按钮","GetButton",nullptr,7,{{"标识",any}});
    method(1,39,"取声音","GetSound",nullptr,8,{{"索引",integer}});
    method(1,40,"置动画数据","SetAnimationData",nullptr,boolean,{{"动画数据",binary}},"从 EVA 或无脚本 SWF 载入动画。");
    method(1,41,"复制组件","CopyElement",nullptr,integer,{{"矢量组件",any,objectArgument},{"精灵索引",integer,optional},{"帧索引",integer,optional},{"层索引",integer,optional}},"目标精灵默认为根精灵，帧和层默认为 0。返回复制后的组件索引。");
    method(1,42,"删除组件","DeleteElement",nullptr,boolean,{{"标识",any},{"精灵索引",integer,optional},{"帧索引",integer,optional},{"层索引",integer,optional}},"省略精灵、帧或层索引时，查找范围为其全部成员。");
    method(1,43,"改变层次","ZOrder",nullptr,boolean,{{"标识",any},{"精灵索引",integer,optional},{"帧索引",integer,optional},{"欲调整到的层次",integer,optional}},"1 移到顶层，2 上移一层，3 下移一层，4 移到底层。");
    method(2,46,"取帧数","GetFrameCount","e_vec_get_frame_count",integer);
    method(2,47,"是否根精灵","IsRootSprite","e_vec_is_root_sprite",boolean);
    method(2,48,"播放","Play","e_vec_play");
    method(2,49,"停止","Stop","e_vec_stop");
    method(2,50,"跳到帧","GotoOneFrame","e_vec_goto_one_frame",boolean,{{"索引",integer}});
    method(2,51,"取当前帧索引","GetCurrentFrame","e_vec_get_current_frame",integer);
    method(2,52,"取帧","GetFrame","e_vec_get_frame",3,{{"索引",integer}});
    method(2,53,"取重复次数","GetReaptCount","e_vec_get_repeat_count",integer);
    method(2,54,"置重复次数","SetReaptCount","e_vec_set_repeat_count",0,{{"次数",integer}},"重复次数为 -1 时持续循环。");
    method(2,55,"取播放速率","GetPlayRate","e_vec_get_play_rate",integer);
    method(2,56,"置播放速率","SetPlayRate","e_vec_set_play_rate",0,{{"速率",integer}});
    method(2,57,"是否正在播放","IsPlaying","e_vec_is_playing",boolean);
    method(3,62,"取层数","GetLayerCount","e_vec_get_layer_count",integer);
    method(3,63,"取层","GetLayer","e_vec_get_layer",4,{{"索引",integer}});
    method(4,69,"取元素数","GetVectorElementCount","e_vec_get_vector_element_count",integer);
    method(4,70,"取深度","GetDepth","e_vec_get_depth",integer);
    method(4,71,"置深度","SetDepth","e_vec_set_depth",0,{{"深度",integer}});
    method(6,80,"取文本","GetText","e_vec_get_text",string);
    method(6,81,"置文本","SetText","e_vec_set_text",0,{{"文本",string}});
    method(6,82,"取文本颜色","GetTextColor","e_vec_get_text_color",integer);
    method(6,83,"置文本颜色","SetTextColor","e_vec_set_text_color",0,{{"文本颜色",integer}});
    method(6,84,"取背景颜色","GetBackColor","e_vec_get_back_color",integer);
    method(6,85,"置背景颜色","SetBackColor","e_vec_set_back_color",0,{{"背景颜色",integer}});
    method(6,86,"置字体","SetFont","e_vec_set_font",0,{{"字体名称",string},{"字体大小",integer},{"字体属性",integer,optional|presence}},"字体属性按位组合。1 粗体，2 斜体，4 下划线，8 删除线。");
    method(6,87,"取字体名称","GetFontName","e_vec_get_font_name",string);
    method(6,88,"取字体尺寸","GetFontSize","e_vec_get_font_size",integer);
    method(6,89,"取字体属性","GetFontAttr","e_vec_get_font_attr",integer);
    method(6,90,"是否只读","GetReadOnly","e_vec_get_read_only",boolean);
    method(6,91,"置只读","SetReadOnly","e_vec_set_read_only",0,{{"只读属性",boolean,optional|presence}});
    method(6,92,"是否可选择文本","GetCanSelect","e_vec_get_can_select",boolean);
    method(6,93,"置可选择","SetCanSelect","e_vec_set_can_select",0,{{"可选择文本属性",boolean,optional|presence}});
    method(6,94,"是否自动换行","GetWordWrap","e_vec_get_word_wrap",boolean);
    method(6,95,"置自动换行","SetWordWrap","e_vec_set_word_wrap",0,{{"自动换行属性",boolean,optional|presence}});
    method(6,96,"是否允许多行","GetMultiline","e_vec_get_multiline",boolean);
    method(6,97,"置允许多行","SetMultiline","e_vec_set_multiline",0,{{"是否允许多行",boolean,optional|presence}});
    method(6,98,"取对齐方式","GetTextAlign","e_vec_get_text_align",integer);
    method(6,99,"置对齐方式","SetTextAlign","e_vec_set_text_align",0,{{"对齐方式",integer}},"0 左对齐，1 右对齐，2 居中。");
    method(6,100,"取光标位置","GetCurPos","e_vec_get_cur_pos",integer);
    method(6,101,"置光标位置","SetCurPos","e_vec_set_cur_pos",0,{{"光标位置",integer}});
    method(6,102,"取起始选择位置","GetStartSelectPos","e_vec_get_start_select_pos",integer);
    method(6,103,"置起始选择位置","SetStartSelectPos","e_vec_set_start_select_pos",0,{{"起始选择位置",integer}});
    method(6,104,"取被选择文本","GetSelText","e_vec_get_sel_text",string);
    method(6,105,"获取焦点","SetFocus","e_vec_set_focus");
    method(7,113,"取图形","GetShape","e_vec_get_shape",5,{{"状态序号",integer},{"元素序号",integer}},"状态 0 弹起，1 鼠标经过，2 按下，3 点击。");
    method(7,114,"置图形","SetShape","e_vec_set_shape",boolean,{{"状态序号",integer},{"元素序号",integer},{"图形",5}});
    method(7,115,"取编辑框","GetEditText","e_vec_get_edit_text",6,{{"状态序号",integer},{"元素序号",integer}});
    method(7,116,"置编辑框","SetEditText","e_vec_set_edit_text",boolean,{{"状态序号",integer},{"编辑框序号",integer},{"编辑框",6}});
    method(8,122,"取声音","GetSound","e_vec_get_sound",binary);
    method(8,123,"置声音","SetSound","e_vec_set_sound",0,{{"声音数据",binary},{"采样率",integer},{"采样位数",integer},{"声道",integer}},"传入 PCM 数据。采样率 0 到 3，采样位数 8 或 16，声道 0 单声道、1 立体声。");
    method(8,124,"播放声音","PlaySound","e_vec_play_sound",0,{{"播放次数",integer,optional|presence}});
    c.group[39]=c.group[84]=c.group[85]=0;
    return c;
}
} // namespace e::catalog
