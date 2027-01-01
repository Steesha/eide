#include "../libs/catalog.hpp"

namespace e::catalog {
void addOfficePlatform(Catalog &c) {
    auto component = [&](const char *name, const char *factory, const char *fields, const char *kinds) {
        int id = c.object(name, factory);
        if (!*fields)
            return Id(id);
        c.props[id] = Str::fromUtf8(fields).split('|');
        const QSet<Str> readOnly{"是否已创建", "版本",       "表格数量",     "文档数量",
                                 "内容总长度", "幻灯片数量", "字体可否嵌入", "字体已嵌入"};
        for (int i = 0; i < c.props[id].size(); ++i) {
            auto key = c.props[id].at(i);
            auto type = kinds[i];
            c.propTypes[id] << (type == 't'   ? "文本型"
                                : type == 'b' ? "逻辑型"
                                : type == 'r' ? "双精度小数型"
                                : type == 'x' ? "字节集"
                                              : "整数型");
            if (!key.isEmpty() && !readOnly.contains(key) && key != "鼠标指针")
                c.writableProperties[id].insert(key);
        }
        return Id(id);
    };
    const Id real = 0x80000501;
    auto excelApp = component(
        "系统Excel程序", "e_os_office_excelApp_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|左|顶|宽|高|标题|位置|显示|允许事件|版本|打印机|全屏显示|默认字体名|默认字体大小|显示比例|是否已创建",
        "iiiitbbxrrrrtibbttbtiib");
    c.command(640, "平台Excel程序创建", "e_os_excel_0", boolean, {{"实例", excelApp}});
    c.command(641, "平台Excel程序释放", "e_os_excel_1", 0, {{"实例", excelApp}});
    c.command(643, "平台Excel程序退出", "e_os_excel_3", 0, {{"实例", excelApp}});
    c.command(644, "平台Excel程序激活窗口", "e_os_excel_4", 0, {{"实例", excelApp}});
    c.command(676, "平台Excel程序取错误信息", "e_os_excel_36", string, {{"实例", excelApp}});
    auto workbook = component(
        "系统Excel工作簿", "e_os_office_workbook_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|内容|内容格式|表格名|表格序号|表格数量|背景图|默认宽度|默认高度|首单元格|尾单元格|是否缩进|缩进量|水平对齐方式|垂直对齐方式|是否适应列宽|是否自动换行|阅读顺序|列宽|行高|字体|字体加粗|字体颜色|字体倾斜|字体名|字体阴影|字体大小|字体穿透线|字体下标|字体上标|字体下标线",
        "iiiitbbxtttiitrrttbiiibbiiiibibtbibbbb");
    c.command(646, "平台Excel工作簿置程序", "e_os_excel_6", boolean,
              {{"实例", workbook}, {"Excel程序对象", excelApp}});
    c.command(647, "平台Excel工作簿释放", "e_os_excel_7", 0, {{"实例", workbook}});
    c.command(654, "平台Excel工作簿打开", "e_os_excel_14", boolean,
              {{"实例", workbook}, {"文件名", string}});
    c.command(655, "平台Excel工作簿关闭", "e_os_excel_15", 0, {{"实例", workbook}});
    c.command(656, "平台Excel工作簿保存", "e_os_excel_16", 0, {{"实例", workbook}, {"文件名", string}});
    c.command(657, "平台Excel工作簿打印预览", "e_os_excel_17", 0, {{"实例", workbook}});
    c.command(658, "平台Excel工作簿打印", "e_os_excel_18", 0,
              {{"实例", workbook},
               {"开始页号", integer},
               {"终止页号", integer},
               {"打印份数", integer},
               {"打印预览", boolean},
               {"活动打印机", string},
               {"输出文件", boolean},
               {"逐份打印", boolean},
               {"输出文件名", string}});
    c.command(659, "平台Excel工作簿激活表格", "e_os_excel_19", 0, {{"实例", workbook}});
    c.command(660, "平台Excel工作簿激活工作簿", "e_os_excel_20", 0, {{"实例", workbook}});
    c.command(661, "平台Excel工作簿新增表格", "e_os_excel_21", 0, {{"实例", workbook}});
    c.command(662, "平台Excel工作簿删除表格", "e_os_excel_22", 0, {{"实例", workbook}});
    c.command(663, "平台Excel工作簿移动表格", "e_os_excel_23", 0,
              {{"实例", workbook}, {"表格序号", string}});
    c.command(664, "平台Excel工作簿添加图片", "e_os_excel_24", 0,
              {{"实例", workbook},
               {"文件名", string},
               {"链接到文件", boolean},
               {"全部保存", boolean},
               {"左坐标", real},
               {"顶坐标", real},
               {"宽度", real},
               {"高度", real}});
    c.command(665, "平台Excel工作簿清空", "e_os_excel_25", 0, {{"实例", workbook}});
    c.command(666, "平台Excel工作簿合并", "e_os_excel_26", 0, {{"实例", workbook}});
    c.command(667, "平台Excel工作簿解除合并", "e_os_excel_27", 0, {{"实例", workbook}});
    c.command(668, "平台Excel工作簿选定", "e_os_excel_28", 0, {{"实例", workbook}});
    c.command(669, "平台Excel工作簿自动调整", "e_os_excel_29", 0, {{"实例", workbook}});
    c.command(670, "平台Excel工作簿置单元格边框", "e_os_excel_30", 0,
              {{"实例", workbook}, {"线条样式", integer}, {"边框粗细", integer}, {"RGB颜色", integer}});
    c.command(677, "平台Excel工作簿取错误信息", "e_os_excel_37", string, {{"实例", workbook}});
    auto chart = component(
        "系统Excel图表", "e_os_office_chart_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|图表类型|标题|X轴标题|Y轴标题|左|顶|宽|高|绘制方式|Y轴首|Y轴尾|X轴首|X轴尾",
        "iiiitbbxitttrrrritttt");
    c.command(671, "平台Excel图表置表格", "e_os_excel_31", 0, {{"实例", chart}, {"工作簿", workbook}});
    c.command(672, "平台Excel图表释放", "e_os_excel_32", 0, {{"实例", chart}});
    c.command(674, "平台Excel图表设置系列", "e_os_excel_34", boolean,
              {{"实例", chart}, {"系列ID", integer}, {"系列名", string}, {"数据标签", integer}});
    c.command(675, "平台Excel图表添加", "e_os_excel_35", boolean, {{"实例", chart}});
    c.command(678, "平台Excel图表取错误信息", "e_os_excel_38", string, {{"实例", chart}});
    auto wordApp = component(
        "系统Word程序", "e_os_office_wordApp_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|左|顶|宽|高|窗口标题|窗口状态|显示|版本|打印机|全屏显示|显示比例|网格线|是否已创建",
        "iiiitbbxiiiitibttbibb");
    c.command(680, "平台Word程序创建", "e_os_word_0", boolean, {{"实例", wordApp}});
    c.command(681, "平台Word程序释放", "e_os_word_1", 0, {{"实例", wordApp}});
    c.command(683, "平台Word程序退出", "e_os_word_3", 0, {{"实例", wordApp}});
    c.command(684, "平台Word程序激活窗口", "e_os_word_4", 0, {{"实例", wordApp}});
    c.command(713, "平台Word程序取错误信息", "e_os_word_33", string, {{"实例", wordApp}});
    auto documents = component(
        "系统Word文档集", "e_os_office_documents_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|文档数量|文档索引|内容|内容总长度|首选定|尾选定|字体|大写格式|字体动态效果|字体加粗|字体颜色|双删除线|着重号|阳文|阴文|字体隐藏|倾斜|最小字号|字体名|字体大小|东亚字体名|空心|文字位置|字体缩放比|阴影|小写字母|字符间距|删除线|下标|上标|下划线|下划线颜色|对齐方式|页面设置|下页边距|行字符数|首页送纸盒|其他页送纸盒|页脚距离|额外页边距|装订线位置|装订线风格|页眉距离|版式模式|左边界距离|右边界距离|顶边界距离|页行数|边距相等|页面方向|页高|页宽|纸张大小|阅读顺序|分节符类型|打印两页|垂直对齐方式",
        "iiiitbbxiitiiiiiiiiiiiiiiititiiiiiiiiiiiiiiiiiiiiiiiiiiibiiiiiibi");
    c.command(685, "平台Word文档集置程序", "e_os_word_5", boolean,
              {{"实例", documents}, {"对象名", wordApp}, {"是否添加文档", boolean}});
    c.command(686, "平台Word文档集释放", "e_os_word_6", 0, {{"实例", documents}});
    c.command(691, "平台Word文档集添加文档", "e_os_word_11", boolean, {{"实例", documents}});
    c.command(692, "平台Word文档集打开", "e_os_word_12", boolean,
              {{"实例", documents}, {"文件名", string}});
    c.command(712, "平台Word文档集关闭", "e_os_word_32", boolean, {{"实例", documents}});
    c.command(693, "平台Word文档集保存", "e_os_word_13", 0, {{"实例", documents}, {"文件名", string}});
    c.command(694, "平台Word文档集打印预览", "e_os_word_14", 0, {{"实例", documents}});
    c.command(695, "平台Word文档集关闭打印预览", "e_os_word_15", 0, {{"实例", documents}});
    c.command(697, "平台Word文档集激活文档", "e_os_word_17", 0, {{"实例", documents}});
    c.command(698, "平台Word文档集输入文本", "e_os_word_18", 0,
              {{"实例", documents}, {"输入类型", integer}, {"输入内容", string}});
    c.command(699, "平台Word文档集全选", "e_os_word_19", 0, {{"实例", documents}});
    c.command(700, "平台Word文档集转到", "e_os_word_20", 0,
              {{"实例", documents},
               {"项目类型", integer},
               {"项目位置", integer},
               {"项数", integer},
               {"项名称", string}});
    c.command(701, "平台Word文档集左移", "e_os_word_21", 0,
              {{"实例", documents}, {"度量单位", integer}, {"单位数", integer}, {"延伸", integer}});
    c.command(702, "平台Word文档集右移", "e_os_word_22", 0,
              {{"实例", documents}, {"度量单位", integer}, {"单位数", integer}, {"延伸", integer}});
    c.command(703, "平台Word文档集上移", "e_os_word_23", 0,
              {{"实例", documents}, {"度量单位", integer}, {"单位数", integer}, {"延伸", integer}});
    c.command(704, "平台Word文档集下移", "e_os_word_24", 0,
              {{"实例", documents}, {"度量单位", integer}, {"单位数", integer}, {"延伸", integer}});
    c.command(714, "平台Word文档集取错误信息", "e_os_word_34", string, {{"实例", documents}});
    auto shapes = component("系统Word图形", "e_os_office_shapes_new", "", "");
    c.command(705, "平台Word图形置文档", "e_os_word_25", boolean,
              {{"实例", shapes}, {"Word文档集对象", documents}});
    c.command(706, "平台Word图形释放", "e_os_word_26", 0, {{"实例", shapes}});
    c.command(708, "平台Word图形添加图片", "e_os_word_28", boolean,
              {{"实例", shapes},
               {"图片文件名", string},
               {"链接到文件", boolean},
               {"文档中存储", boolean},
               {"左", real},
               {"顶", real},
               {"宽度", real},
               {"高度", real}});
    c.command(
        709, "平台Word图形添加图形", "e_os_word_29", boolean,
        {{"实例", shapes}, {"图形类型", integer}, {"左", real}, {"顶", real}, {"宽", real}, {"高", real}});
    c.command(710, "平台Word图形添加文本框", "e_os_word_30", boolean,
              {{"实例", shapes},
               {"内容", string},
               {"方向", integer},
               {"左", real},
               {"顶", real},
               {"宽", real},
               {"高", real}});
    c.command(711, "平台Word图形添加艺术字", "e_os_word_31", boolean,
              {{"实例", shapes},
               {"内容", string},
               {"PresetTextEffect", integer},
               {"字体名", string},
               {"字体大小", real},
               {"粗细", boolean},
               {"倾斜", boolean},
               {"左", real},
               {"顶", real}});
    c.command(715, "平台Word图形取错误信息", "e_os_word_35", string, {{"实例", shapes}});
    auto pptApp = component(
        "系统PPT程序", "e_os_office_pptApp_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|左|顶|宽|高|标题|位置|显示|版本|显示比例|是否已创建",
        "iiiitbbxiiiitibtii");
    c.command(720, "平台PPT程序创建", "e_os_ppt_0", boolean, {{"实例", pptApp}});
    c.command(721, "平台PPT程序释放", "e_os_ppt_1", 0, {{"实例", pptApp}});
    c.command(723, "平台PPT程序退出", "e_os_ppt_3", 0, {{"实例", pptApp}});
    c.command(724, "平台PPT程序激活窗口", "e_os_ppt_4", 0, {{"实例", pptApp}});
    c.command(768, "平台PPT程序取错误信息", "e_os_ppt_48", string, {{"实例", pptApp}});
    auto slides = component(
        "系统PPT文稿", "e_os_office_slides_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|幻灯片数量|幻灯片索引|隐藏幻灯片|幻灯片版式|图形索引|黑白视图|视图类型|对齐方式|基准线对齐方式|字体|侧面压缩|基准线偏移|字体加粗|字体颜色|字体可否嵌入|字体已嵌入|阳文|字体倾斜|字体名|远东字体名|字体大小|下标|上标|下划线|页面设置|首幻灯片索引|备注打印方向|幻灯片打印方向|幻灯片宽度|幻灯片高度|幻灯片大小|切换方式|单击切换|定时切换|切换间隔|切换效果|切换隐藏|切换速度|循环播放声音|切换音效|切换音效名|切换声音文件名|动画效果|动画高级模式|动画延迟时间|动画播放后效果|动画是否放映|动画影响背景|动画逆序创建|动画顺序|形状组动画方式|渐变目的颜色|形状动画效果|剪辑隐藏|剪辑循环|剪辑暂停|激活播放|剪辑重新显示|剪辑幻灯片数|循环动画声音|动画音效类型|动画音效名|动画声音文件名|文字动画级别|文字组效果",
        "iiiitbbxiibiibiiiibibibbbbttibbbiiiirriibbiibibittiiiibbbiiiibbbbbibittii");
    c.command(725, "平台PPT文稿置程序", "e_os_ppt_5", boolean,
              {{"实例", slides}, {"PPT程序对象", pptApp}, {"新文稿", boolean}});
    c.command(726, "平台PPT文稿释放", "e_os_ppt_6", 0, {{"实例", slides}});
    c.command(734, "平台PPT文稿打开", "e_os_ppt_14", boolean,
              {{"实例", slides},
               {"文件名", string},
               {"只读方式", boolean},
               {"无标题方式", boolean},
               {"可见打开", boolean}});
    c.command(735, "平台PPT文稿保存", "e_os_ppt_15", boolean,
              {{"实例", slides}, {"文件名", string}, {"格式", integer}, {"嵌入字体", boolean}});
    c.command(736, "平台PPT文稿关闭", "e_os_ppt_16", boolean, {{"实例", slides}});
    c.command(737, "平台PPT文稿打印", "e_os_ppt_17", boolean,
              {{"实例", slides},
               {"开始页码", integer},
               {"终止页码", integer},
               {"打印文件名", string},
               {"打印份数", integer},
               {"逐份打印", boolean}});
    c.command(739, "平台PPT文稿插入幻灯片", "e_os_ppt_19", boolean,
              {{"实例", slides}, {"索引", integer}, {"版式", integer}});
    c.command(740, "平台PPT文稿删除幻灯片", "e_os_ppt_20", boolean, {{"实例", slides}, {"索引", integer}});
    c.command(741, "平台PPT文稿删除全部幻灯片", "e_os_ppt_21", boolean, {{"实例", slides}});
    c.command(743, "平台PPT文稿添加图片", "e_os_ppt_23", boolean,
              {{"实例", slides},
               {"文件名", string},
               {"链接到文件", boolean},
               {"保存图片", boolean},
               {"左边", integer},
               {"顶边", integer},
               {"宽度", integer},
               {"高度", integer}});
    c.command(744, "平台PPT文稿添加图形", "e_os_ppt_24", boolean,
              {{"实例", slides},
               {"类型", integer},
               {"左边", integer},
               {"顶边", integer},
               {"宽度", integer},
               {"高度", integer}});
    c.command(745, "平台PPT文稿添加艺术字", "e_os_ppt_25", boolean,
              {{"实例", slides},
               {"预设效果", integer},
               {"文本", string},
               {"字体名称", string},
               {"字体大小", integer},
               {"加粗", boolean},
               {"倾斜", boolean},
               {"左边", integer},
               {"顶边", integer}});
    c.command(746, "平台PPT文稿添加文本框", "e_os_ppt_26", boolean,
              {{"实例", slides},
               {"文本", string},
               {"方向", integer},
               {"左边", integer},
               {"顶边", integer},
               {"宽度", integer},
               {"高度", integer},
               {"自动调整大小", boolean},
               {"左边界距离", integer},
               {"右边界距离", integer},
               {"顶边界距离", integer},
               {"底边界距离", integer},
               {"自动折行", boolean},
               {"水平定位类型", integer},
               {"垂直定位类型", integer}});
    c.command(747, "平台PPT文稿添加单色背景", "e_os_ppt_27", boolean,
              {{"实例", slides},
               {"颜色", integer},
               {"过渡样式", integer},
               {"过渡变量", integer},
               {"过渡程度", real}});
    c.command(748, "平台PPT文稿添加双色背景", "e_os_ppt_28", boolean,
              {{"实例", slides},
               {"过渡样式", integer},
               {"颜色1", integer},
               {"颜色2", integer},
               {"过渡变量", integer}});
    c.command(749, "平台PPT文稿添加预设背景", "e_os_ppt_29", boolean,
              {{"实例", slides}, {"过渡样式", integer}, {"预设过渡", integer}, {"过渡变量", integer}});
    c.command(750, "平台PPT文稿添加图案背景", "e_os_ppt_30", boolean,
              {{"实例", slides}, {"图案", integer}});
    c.command(751, "平台PPT文稿添加预设纹理", "e_os_ppt_31", boolean,
              {{"实例", slides}, {"图案", integer}});
    c.command(752, "平台PPT文稿添加背景图", "e_os_ppt_32", boolean, {{"实例", slides}, {"文件名", string}});
    c.command(769, "平台PPT文稿取错误信息", "e_os_ppt_49", string, {{"实例", slides}});
    auto show = component(
        "系统PPT播放", "e_os_office_show_new",
        "左边|顶边|宽度|高度|标记|可视|禁止|鼠标指针|高级模式|起始幻灯片|结束幻灯片|循环放映|画笔颜色|放映类型|显示动画|旁白方式",
        "iiiitbbxiiibiibb");
    c.command(753, "平台PPT播放置文稿", "e_os_ppt_33", boolean, {{"实例", show}, {"PPT文稿对象", slides}});
    c.command(754, "平台PPT播放释放", "e_os_ppt_34", 0, {{"实例", show}, {"PPT文稿对象", slides}});
    c.command(758, "平台PPT播放放映", "e_os_ppt_38", boolean, {{"实例", show}});
    c.command(759, "平台PPT播放结束", "e_os_ppt_39", 0, {{"实例", show}});
    c.command(760, "平台PPT播放切换", "e_os_ppt_40", boolean, {{"实例", show}, {"索引", integer}});
    c.command(761, "平台PPT播放到首张", "e_os_ppt_41", boolean, {{"实例", show}});
    c.command(762, "平台PPT播放到尾张", "e_os_ppt_42", boolean, {{"实例", show}});
    c.command(763, "平台PPT播放下一张", "e_os_ppt_43", boolean, {{"实例", show}});
    c.command(764, "平台PPT播放上一张", "e_os_ppt_44", boolean, {{"实例", show}});
    c.command(765, "平台PPT播放设放映指针", "e_os_ppt_45", boolean,
              {{"实例", show}, {"指针类型", integer}, {"指针颜色", integer}});
    c.command(766, "平台PPT播放擦除笔迹", "e_os_ppt_46", boolean, {{"实例", show}});
    c.command(767, "平台PPT播放画线", "e_os_ppt_47", boolean,
              {{"实例", show},
               {"起点横坐标", integer},
               {"起点纵坐标", integer},
               {"终点横坐标", integer},
               {"终点纵坐标", integer},
               {"宽度", integer}});
    c.command(770, "平台PPT播放取错误信息", "e_os_ppt_50", string, {{"实例", show}});
}
} // namespace e::catalog
