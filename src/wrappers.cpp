#include "project.hpp"
#include <QRegularExpression>

namespace e {
// These Delphi libraries construct their SDK type and command tables at
// startup. The 1.0 interface follows GetNewInf's exact slot order, including
// empty entries. Never execute a plug-in to populate the editor.
Library dynamicVcl(const Bytes &image) {
    Library lib;
    lib.major=1;
    if(image.contains("{6793B367-79D9-43F3-88B7-5EB6CF04B618}")) {
        lib.guid="{6793B367-79D9-43F3-88B7-5EB6CF04B618}";
        lib.caption="VCLBase";
        lib.types=Str("|VCL窗体|VCL面板|VCL表格|VCL高级组合框|选择颜色对话框|寻找文本对话框|带标签编辑框|掩码编辑框|位图按钮|单选分组框|键值编辑器||热键框|打开图片文件对话框|滚动框|高级分隔条|VCL分割条|单一实例|GIF动画按钮").split('|');
        lib.commands=Str("设置提示|取单元格文本|置单元格文本|取单元格附加数据|置单元格附加数据|加入项目|取项目|修改项目|取项目数|打开|打开|关闭|置文本|取文本|置类型|取类型|置下拉列表文本|取下拉列表文本|置只读|取只读|置掩码|取掩码|置键名称|取键名称|置最大输入长度|取最大输入长度|置值|取值|置选择区|取选择区|有下拉列表|删除行|查找行|插入行|打开").split('|');
        lib.group.fill(-1,lib.commands.size());
        lib.props[2]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|底色").split('|');
        lib.members[3]={0};
        lib.props[3]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|边框|底色|底图|底图方式|对齐").split('|');
        lib.members[4]={1,2,3,4};
        lib.events[4]=Str("列被移动|行被移动|单元格被选择").split('|');
        lib.props[4]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|有边框|列数|行数|当前列|当前行|默认列宽度|默认行高度|当前单元格可否编辑|固定行列颜色|固定列数|固定行数|表格高度|表格宽度|表格线宽度|首可见列|首可见行|可见列数|可见行数|滚动条|显示固定列表格线|显示固定行表格线|显示纵向表格线|显示横向表格线|区域选择|高亮选中|可调整行高|可调整列宽|可调整行位置|可调整列位置|允许编辑|Tab键移动焦点|整行选择|总是显示编辑框|滚动条跟踪").split('|');
        lib.members[5]={5,6,7,8};
        lib.events[5]=Str("开始编辑|结束编辑|列表项被选择|编辑内容被改变|将弹出列表").split('|');
        lib.props[5]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|类型|下拉列表项目数|图片组|内容|自动补全|显示建议|自动添加|建议搜索|过滤前缀|使用Tab键|上下箭头键显示建议|已下拉|现行选中项|编辑框最大允许长度|编辑框起始选择位置|编辑框被选择字符数").split('|');
        lib.members[6]={9};
        lib.props[6]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|颜色").split('|');
        lib.members[7]={10,11};
        lib.events[7]=Str("查找下一个|被显示|被关闭").split('|');
        lib.props[7]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|寻找文本|向下查找|全字匹配|区分大小写|禁止查找方向|禁止全字匹配|禁止区分大小写|隐藏查找方向|隐藏全字匹配|隐藏区分大小写|继续查找").split('|');
        lib.events[8]=Str("内容被修改|编辑框被双击|标签被单击|标签被双击").split('|');
        lib.props[8]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|边框|内容|文本颜色|背景颜色|字体|标题位置|标题|标题内容|标题文本颜色|标题背景颜色|标题字体|标题提示文本|是否启用标题提示|只读|最大长度|提示文本|是否启用提示|英文大小写").split('|');
        lib.events[9]=Str("数据被录入|数据被修改|数据格式错误").split('|');
        lib.props[9]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|掩码|底色|边缘倾斜|左边|顶边|右边|底边|边框|英文大小写|只读|内容|字体|文本颜色").split('|');
        lib.events[10]=Str("被单击").split('|');
        lib.props[10]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|图片|类型|图片位置|边距|图片数量|间距|标题|字体").split('|');
        lib.events[11]=Str("选中项被改变").split('|');
        lib.props[11]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|列数|现行选中项|单选项|立体边框|标题|底色|字体").split('|');
        lib.members[12]={12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33};
        lib.events[12]=Str("编辑按钮被按下|列表被下拉|文本被改变|文本正在被改变|数据被确认|刷新表格|取掩码|取文本|行被删除|选中表格被改变|置文本|首可见行或首可见列被改变|表格被单击|表格被双击").split('|');
        lib.props[12]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|键值项目|行数|列数|当前行|当前列|显示设置|显示标题栏|自动调整键列尺寸|不固定键列|下拉列表最大高度|键设置|可编辑键|可添加键|可删除键|键不可重复|键值标题|边框风格|默认行高度|默认列宽度|当前单元格可否编辑|自动刷新|标题栏颜色|固定列数|表格宽度|表格高度|表格线宽度|首可见行|首可见列|表格设置|显示固定行表格线|显示固定列表格线|显示横向表格线|显示纵向表格线|区域选择|高亮选中|可调整行高|可调整列宽|可调整行位置||允许编辑|Tab键移动焦点|整行选择|总是显示编辑框|滚动条跟踪|滚动条|可见行数|可见列数|立体风格|底色|字体").split('|');
        lib.events[14]=Str("热键被改变").split('|');
        lib.props[14]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|键|功能键|自动添加Shift键|自动添加Ctrl键|自动添加Alt键|编辑键|屏蔽键|屏蔽非功能键|屏蔽Shift键|屏蔽Ctrl键|屏蔽Alt键|屏蔽Ctrl和Shift键|屏蔽Alt和Shift键|屏蔽Ctrl和Alt键|屏蔽Ctrl和Alt和Shift键").split('|');
        lib.members[15]={34};
        lib.props[15]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|文件名|过滤器|初始过滤器|初始目录|默认文件后缀|创建时提示|文件必须存在|目录必须存在").split('|');
        lib.props[16]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|边框|自动调整滚动条|自动调整尺寸|横向滚动条|显示横向滚动条|横向滚动条尺寸|横向滚动条位置|纵向滚动条|显示纵向滚动条|纵向滚动条尺寸|纵向滚动条位置|底色").split('|');
        lib.events[17]=Str("正在改变大小|被移动").split('|');
        lib.props[17]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|对齐|最小尺寸|自动吸附|移动时显示方式|默认渐变起始颜色|默认渐结束始颜色|高亮渐变起始颜色|高亮渐变结束颜色|渐变速度").split('|');
        lib.events[18]=Str("正在改变大小|被移动").split('|');
        lib.props[18]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|对齐|斜边|底色|最小尺寸|自动吸附|移动时显示方式").split('|');
        lib.props[19]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|标识文本|实例已存在").split('|');
        lib.events[20]=Str("被单击").split('|');
        lib.props[20]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|标题|标题字体|标题颜色|图片1|图片2|图片位置|边距|间距").split('|');
        lib.signatures[0]={"",{"内容 文本型"}};
        lib.signatures[1]={"文本型",{"行 整数型","列 整数型"}};
        lib.signatures[2]={"逻辑型",{"行 整数型","列 整数型","值 文本型"}};
        lib.signatures[3]={"整数型",{"行 整数型","列 整数型"}};
        lib.signatures[4]={"逻辑型",{"行 整数型","列 整数型","值 整数型"}};
        lib.signatures[5]={"逻辑型",{"项目文本 文本型","[图片索引 整数型]","[选中图片索引 整数型]","[缩进 整数型]","[项目数值 整数型]"}};
        lib.signatures[6]={"逻辑型",{"项目索引 整数型","[项目文本 文本型 参考]","[图片索引 整数型 参考]","[选中图片索引 整数型 参考]","[缩进 整数型 参考]","[项目数值 整数型 参考]"}};
        lib.signatures[7]={"逻辑型",{"项目索引 整数型","[项目文本 文本型]","[图片索引 整数型]","[选中图片索引 整数型]","[缩进 整数型]","[项目数值 整数型]"}};
        lib.signatures[8]={"整数型",{}};
        lib.signatures[9]={"逻辑型",{}};
        lib.signatures[10]={"逻辑型",{}};
        lib.signatures[11]={"",{}};
        lib.signatures[12]={"逻辑型",{"行 整数型","列 整数型","内容 文本型"}};
        lib.signatures[13]={"文本型",{"行 整数型","列 整数型"}};
        lib.signatures[14]={"逻辑型",{"索引 整数型","类型 整数型"}};
        lib.signatures[15]={"整数型",{"索引 整数型"}};
        lib.signatures[16]={"逻辑型",{"索引 整数型","列表项 文本型"}};
        lib.signatures[17]={"文本型",{"索引 整数型"}};
        lib.signatures[18]={"逻辑型",{"索引 整数型","只读 逻辑型"}};
        lib.signatures[19]={"逻辑型",{"索引 整数型"}};
        lib.signatures[20]={"逻辑型",{"索引 整数型","掩码 文本型"}};
        lib.signatures[21]={"文本型",{"索引 整数型"}};
        lib.signatures[22]={"逻辑型",{"索引 整数型","名称 文本型"}};
        lib.signatures[23]={"文本型",{"索引 整数型"}};
        lib.signatures[24]={"逻辑型",{"索引 整数型","长度 整数型"}};
        lib.signatures[25]={"整数型",{"索引 整数型"}};
        lib.signatures[26]={"逻辑型",{"键名称 文本型","值 文本型"}};
        lib.signatures[27]={"文本型",{"键名称 文本型"}};
        lib.signatures[28]={"逻辑型",{"左边 整数型","顶边 整数型","右边 整数型","底边 整数型"}};
        lib.signatures[29]={"逻辑型",{"左边 整数型 参考","顶边 整数型 参考","右边 整数型 参考","底边 整数型 参考"}};
        lib.signatures[30]={"逻辑型",{"索引 整数型"}};
        lib.signatures[31]={"逻辑型",{"行索引 整数型"}};
        lib.signatures[32]={"整数型",{"键名称 文本型"}};
        lib.signatures[33]={"整数型",{"键名称 文本型","值 文本型","添加 逻辑型"}};
        lib.signatures[34]={"逻辑型",{}};
        return lib;
    }
    if(image.contains("{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}")) {
        lib.guid="{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}";
        lib.caption="jedi";
        lib.types=Str("鼠标手势框|文件名编辑框|目录编辑框|每日一贴|字体选择框|带按钮编辑框").split('|');
        lib.commands=Str("开始|结束|跟踪|按下|按下|载入文件|存入文件|打开|按下").split('|');
        lib.group.fill(-1,lib.commands.size());
        lib.members[1]={0,1,2};
        lib.events[1]=Str("组合手势|上|下|左|右|左上|左下|右上|右下").split('|');
        lib.props[1]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|接收组合手势|检测单位|正在检测|底色|边框").split('|');
        lib.members[2]={3};
        lib.events[2]=Str("显示对话框后|显示对话框前|按钮被单击|拖拽文件|内容被改变").split('|');
        lib.props[2]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|允许拖放|添加引号|自动选择设置|自动选择文件|自动选择目录|自动选择网页浏览历史|自动选择网页浏览近期|自动完成设置|自动提示|自动附加|自动添加搜索|自动过滤前缀|方向键显示下拉框|平面按钮|按钮宽度|默认后缀|所有文件|对话框类型|对话框设置|只读方式打开|覆盖提示|隐藏只读复选框|不改变目录|显示帮助按钮|取消检查无效字符|允许多选|扩展标记|路径必须存在|文件必须存在|询问创建|忽略共享错误|只读提示|不可创建文件|不显示网络按钮|显示短文件名|老式对话框|取快捷方式文件|可调整尺寸|不添加到近期打开列表|显示隐藏文件|对话框标题|直接输入|禁止状态背景颜色|禁止状态文本颜色|掩码|文件名|过滤器|过滤器索引|单线边框|图片|图片类型|初始目录|分割图片|只读|显示按钮|内容|长文件名|短文件名|底色|字体|边框类型").split('|');
        lib.members[3]={4};
        lib.events[3]=Str("显示对话框后|显示对话框前|按钮被单击|拖拽文件|内容被改变").split('|');
        lib.props[3]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|允许拖放|提示文本|自动选择设置|自动选择文件|自动选择目录|自动选择网页浏览历史|自动选择网页浏览近期|自动完成设置|自动提示|自动附加|自动添加搜索|自动过滤器前缀|方向键显示下拉框|平面按钮|按钮宽度|对话框类型|显示新建文件夹按钮|直接输入|禁止状态背景颜色|禁止状态文本颜色|掩码|单线边框|图片|图片类型|初始目录|分割图片|只读|显示按钮|内容|长文件名|短文件名|底色|字体|边框类型").split('|');
        lib.members[4]={5,6,7};
        lib.events[4]=Str("启动前|关闭后").split('|');
        lib.props[4]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|提示标题|提示标题字体|提示标题颜色|提示内容|提示内容字体|提示内容颜色|窗口标题|在启动时显示|提示框标题|隐藏提示框|样式|底色|关闭按钮标题|禁用关闭按钮|显示关闭按钮|下一帖按钮标题|禁用下一帖按钮|显示下一帖按钮").split('|');
        lib.events[5]=Str("字体被选择").split('|');
        lib.props[5]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|背景颜色|字体颜色|字体|选项|字体预览|只列出Ansi字体|只列出全真字体|只列出定宽字体|只列出非OEM字体|只列出OEM字体|||||被选字体名称|被选字体索引|高亮背景颜色|高亮字体颜色").split('|');
        lib.members[6]={8};
        lib.events[6]=Str("按钮被单击").split('|');
        lib.props[6]=Str("左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|文本位置|总是启用按钮|自动完成项|自动完成设置|自动提示|自动附加|自动添加搜索|自动过滤器前缀|方向键显示下拉框|边框类型|平面按钮|按钮宽度|直接输入|禁止状态背景颜色|禁止状态文本颜色|掩码|单线边框|图片|图片类型|分割图片|显示按钮|内容|底色|字体|只读").split('|');
        lib.signatures[0]={"",{"鼠标横向位置 整数型","鼠标纵向位置 整数型"}};
        lib.signatures[1]={"",{}};
        lib.signatures[2]={"",{"鼠标横向位置 整数型","鼠标纵向位置 整数型"}};
        lib.signatures[3]={"",{}};
        lib.signatures[4]={"",{}};
        lib.signatures[5]={"逻辑型",{"文件名 文本型"}};
        lib.signatures[6]={"逻辑型",{"文件名 文本型"}};
        lib.signatures[7]={"逻辑型",{}};
        lib.signatures[8]={"",{}};
        return lib;
    }
    return {};
}


// An NPK contains translations and COM dispatch IDs. Its member names are
// useful for editing. It is not an FNE command table, and a Windows COM
// installation is still required to access the objects at runtime.
Library readNpk(const Str &path,const Bytes &data) {
    auto text=gb(data);
    require(text.startsWith("@@ 易语言COM包装支持库"),"无效的易语言 COM 包装库");
    Library lib;
    lib.name=QFileInfo(path).fileName();
    lib.major=1;
    QMap<Str,Str> names;
    bool entries=false;
    static const QRegularExpression record("^\\d+,\\s*\\{[^}]+\\},\\s*([^,]+),");
    int last=-1;
    for(auto &raw:text.split('\n')) {
        auto line=raw.trimmed();
        if(line.isEmpty()) continue;
        if(line.startsWith("@@ ")) {
            auto kind=line.section('=',0,0).mid(3).trimmed();
            auto parts=line.section('=',1).trimmed().split(',');
            for(auto &part:parts) part=part.trimmed();
            if(kind=="TypeLib" || kind=="类型库") {
                lib.guid=parts.value(0)+"#"+parts.value(1)+"#"+parts.value(2);
                lib.caption=parts.value(3);
            } else if(kind=="OCX" || kind=="组件") {
                lib.guid=parts.value(0)+"##0";lib.caption=parts.value(1);
            }
            entries=kind=="接口" || kind=="Interface";
            last=-1;
        } else if(entries) {
            auto m=record.match(line);
            if(!m.hasMatch()) continue;
            auto name=m.captured(1).trimmed();
            if(!names.contains(name)) lib.completions.append({name,{},{}});
            lib.interfaceData+=line.remove(' ');
        } else if(line.startsWith("##1 ") || line.startsWith("##0 ")) {
            auto original=line.section('=',0,0).mid(4).trimmed();
            auto translated=line.section('=',1).trimmed();
            last=-1;
            auto pieces=original.split('.');
            if(line.startsWith("##0 ")) {names[original]=Str{};continue;}
            if(pieces.size()>2) continue;
            auto name=translated.isEmpty()?pieces.last():translated;
            names[original]=name;
            auto owner=pieces.size()==1?Str{}:names.value(pieces[0],pieces[0]);
            if(pieces.size()>1 && owner.isEmpty()) continue;
            last=lib.completions.size();
            lib.completions.append({name,owner,{}});
        } else if(last>=0) {
            auto &help=lib.completions[last].help;
            if(help.size()<2048) help+=(help.isEmpty()?Str{}:"\n")+line;
        }
    }
    require(!lib.guid.isEmpty() && !lib.interfaceData.isEmpty(),"COM 包装库缺少组件标识或接口信息");
    return lib;
}
} // namespace e
