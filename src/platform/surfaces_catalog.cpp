#include "../libs/catalog.hpp"

namespace e::catalog {
void addSurfacesPlatform(Catalog &c) {
    constexpr Id real = 0x80000601, single = 0x80000501, byteKind = 0x80000101;
    auto input = c.object("平台输入设备", "e_surface_new_input");
    auto layer = c.object("平台滚动图层", "e_surface_new_layer");
    auto screen = c.object("平台绘图屏幕", "e_surface_new_screen");
    auto audio = c.object("平台声场", "e_surface_new_audio");
    auto wave = c.object("平台声音缓冲", "e_surface_new_wave");
    auto sprite = c.object("平台绘图精灵", "e_surface_new_sprite");
    auto page = c.object("平台绘图表面", "e_surface_new_page");
    c.command(306, "平台读入滚动图", "e_surface_layer_file", boolean,
              {{"图层", layer}, {"屏幕", screen}, {"文件", string}, {"存储", integer}});
    c.command(307, "平台关联滚动图", "e_surface_layer_use", boolean, {{"图层", layer}, {"来源", page}});
    c.command(308, "平台移动滚动图", "e_surface_layer_move", boolean,
              {{"图层", layer}, {"横", integer}, {"纵", integer}, {"绝对", boolean}});
    c.command(309, "平台平铺滚动图", "e_surface_layer_draw", boolean,
              {{"图层", layer}, {"目标", page}, {"横", integer}, {"纵", integer}, {"透空", boolean}});
    c.command(310, "平台关联窗口输入", "e_surface_input_attach", boolean,
              {{"设备", input}, {"窗口", integer}});
    c.command(311, "平台提交输入状态", "e_surface_input_update", boolean, {{"设备", input}});
    c.command(312, "平台输入位置边界", "e_surface_input_bounds", boolean,
              {{"设备", input},
               {"摇杆", boolean},
               {"左", integer},
               {"顶", integer},
               {"右", integer},
               {"底", integer}});
    c.command(313, "平台输入位置倍率", "e_surface_input_scale", boolean,
              {{"设备", input}, {"摇杆", boolean}, {"倍率", real}});
    c.command(314, "平台写入输入位置", "e_surface_input_set", boolean,
              {{"设备", input}, {"摇杆", boolean}, {"无界", boolean}, {"横", integer}, {"纵", integer}});
    c.command(315, "平台读取输入位置", "e_surface_input_get", boolean,
              {{"设备", input},
               {"摇杆", boolean},
               {"类型", integer},
               {"横", integer, ref},
               {"纵", integer, ref}});
    c.command(316, "平台取输入倍率", "e_surface_input_factor", single,
              {{"设备", input}, {"摇杆", boolean}});
    c.command(317, "平台读取滚轮", "e_surface_input_scroll", boolean,
              {{"设备", input}, {"方向", integer}, {"距离", integer, ref}});
    c.command(318, "平台启用窗口输入", "e_surface_input_enable", boolean,
              {{"设备", input}, {"鼠标", boolean}, {"键盘", boolean}, {"摇杆", boolean}});
    c.command(319, "平台窗口输入周期", "e_surface_input_interval", boolean,
              {{"设备", input}, {"毫秒", integer}});
    c.command(320, "平台窗口输入优先", "e_surface_input_priority", boolean,
              {{"设备", input}, {"键盘", boolean}, {"优先", boolean}});
    c.command(321, "平台读取按键状态", "e_surface_input_key", integer,
              {{"设备", input}, {"键值", integer}});
    c.command(322, "平台输入按钮数量", "e_surface_input_buttons", integer,
              {{"设备", input}, {"摇杆", boolean}});
    c.command(323, "平台查询输入键名", "e_surface_input_name", boolean,
              {{"键值", integer}, {"名称", string, ref}});
    c.command(1980, "平台输入设置面板", "e_surface_input_panel", boolean,
              {{"设备", input}, {"父窗口", integer}, {"摇杆", boolean}});
    c.command(1981, "平台控制器独占", "e_surface_input_exclusive", boolean,
              {{"设备", input}, {"独占", boolean}});
    c.command(1982, "平台控制器振动", "e_surface_input_rumble", boolean,
              {{"设备", input}, {"低频强度", integer}, {"高频强度", integer}});
    c.command(324, "平台建立显示缓存", "e_surface_screen_setup", boolean,
              {{"屏幕", screen},
               {"组件", integer},
               {"宽", integer},
               {"高", integer},
               {"色深", integer},
               {"全屏", boolean}});
    c.command(325, "平台载入显示图像", "e_surface_screen_file", boolean,
              {{"屏幕", screen}, {"文件", string}, {"仅调色板", boolean}});
    c.command(326, "平台显示缓存帧", "e_surface_screen_present", boolean,
              {{"屏幕", screen}, {"异步", boolean}, {"拉伸", boolean}, {"计时", boolean}});
    c.command(327, "平台显示色表单元", "e_surface_screen_entry", boolean,
              {{"屏幕", screen}, {"索引", integer}, {"红", integer}, {"绿", integer}, {"蓝", integer}});
    c.command(328, "平台显示色表分量", "e_surface_screen_channel", integer,
              {{"屏幕", screen}, {"索引", integer}, {"分量", integer}});
    c.command(329, "平台显示色表更新", "e_surface_screen_palette", boolean,
              {{"屏幕", screen}, {"灰度", boolean}, {"红", integer}, {"绿", integer}, {"蓝", integer}});
    c.command(330, "平台显示色表过渡", "e_surface_screen_fade_palette", boolean,
              {{"屏幕", screen}, {"速度", integer}, {"色表", integer, 32}});
    c.command(331, "平台显示缓存参数", "e_surface_screen_info", integer,
              {{"屏幕", screen}, {"项目", integer}});
    c.command(332, "平台取得显示缓存", "e_surface_screen_page", page,
              {{"屏幕", screen}, {"前端", boolean}});
    c.command(333, "平台当前显示模式", "e_surface_screen_mode", boolean,
              {{"屏幕", screen},
               {"索引", integer},
               {"宽", integer, ref},
               {"高", integer, ref},
               {"色深", integer, ref}});
    c.command(334, "平台支持显示模式", "e_surface_screen_supports", boolean,
              {{"屏幕", screen}, {"宽", integer}, {"高", integer}, {"色深", integer}});
    c.command(335, "平台等待显示周期", "e_surface_screen_wait", boolean, {{"屏幕", screen}});
    c.command(336, "平台设置绘图缓存位置", "e_surface_screen_cache", 0,
              {{"屏幕", screen}, {"优先显示适配器", boolean}});
    c.command(337, "平台调整显示缓存", "e_surface_screen_resize", boolean,
              {{"屏幕", screen}, {"宽", integer}, {"高", integer}, {"色深", integer}});
    c.command(338, "平台显示帧过渡", "e_surface_screen_fade", boolean,
              {{"屏幕", screen}, {"速度", integer}, {"到黑色", boolean}});
    c.command(339, "平台创建绘图表面", "e_surface_page_new", boolean,
              {{"表面", page}, {"屏幕", screen}, {"宽", integer}, {"高", integer}, {"存储", integer}});
    c.command(340, "平台装入绘图表面", "e_surface_page_load", boolean,
              {{"表面", page}, {"屏幕", screen}, {"文件", string}, {"存储", integer}});
    c.command(341, "平台交换表面像素", "e_surface_page_put", boolean,
              {{"表面", page}, {"横", integer}, {"纵", integer}, {"颜色", integer}, {"不透明度", integer}});
    c.command(342, "平台读取表面像素", "e_surface_page_get", integer,
              {{"表面", page}, {"横", integer}, {"纵", integer}});
    c.command(343, "平台绘制表面线段", "e_surface_page_line", boolean,
              {{"表面", page},
               {"左", integer},
               {"顶", integer},
               {"右", integer},
               {"底", integer},
               {"颜色", integer},
               {"反转", boolean}});
    c.command(344, "平台绘制表面矩形", "e_surface_page_rect", boolean,
              {{"表面", page},
               {"左", integer},
               {"顶", integer},
               {"右", integer},
               {"底", integer},
               {"圆角", integer},
               {"颜色", integer},
               {"填充", boolean}});
    c.command(345, "平台绘制表面圆形", "e_surface_page_circle", boolean,
              {{"表面", page},
               {"横", integer},
               {"纵", integer},
               {"半径", integer},
               {"颜色", integer},
               {"填充", boolean}});
    c.command(346, "平台填充绘图表面", "e_surface_page_fill", boolean, {{"表面", page}, {"颜色", integer}});
    c.command(347, "平台绘制表面文字", "e_surface_page_text", boolean,
              {{"表面", page},
               {"文本", string},
               {"颜色", integer},
               {"左", integer},
               {"顶", integer},
               {"右", integer},
               {"底", integer},
               {"换行", boolean}});
    c.command(348, "平台写出绘图表面", "e_surface_page_save", boolean, {{"表面", page}, {"文件", string}});
    c.command(349, "平台表面块传送", "e_surface_blit", boolean,
              {{"来源", page},
               {"目标", page},
               {"横", integer},
               {"纵", integer},
               {"左", integer},
               {"顶", integer},
               {"右", integer},
               {"底", integer},
               {"透空", boolean},
               {"翻转", integer},
               {"效果", integer},
               {"强度", integer},
               {"宽", integer},
               {"高", integer},
               {"比例", real},
               {"角度", real}});
    c.command(350, "平台表面透明色", "e_surface_page_set_key", boolean,
              {{"表面", page}, {"颜色", integer}, {"顶点", boolean}});
    c.command(351, "平台取表面透明色", "e_surface_page_key", integer, {{"表面", page}});
    c.command(352, "平台表面候选字体", "e_surface_page_font", boolean,
              {{"表面", page}, {"名称", string}, {"宽", integer}, {"高", integer}, {"字重", integer}});
    c.command(353, "平台表面应用字体", "e_surface_page_apply_font", boolean, {{"表面", page}});
    c.command(354, "平台绘图表面锁", "e_surface_page_lock", boolean, {{"表面", page}, {"加锁", boolean}});
    c.command(355, "平台绘图表面尺寸", "e_surface_page_size", integer, {{"表面", page}, {"纵向", boolean}});
    c.command(356, "平台表面透明度数组", "e_surface_page_mask", byteKind, {{"表面", page}});
    c.signatures[356].result += "[]";
    c.signatures[356].abi->flags |= 64;
    c.command(357, "平台表面更新透明度", "e_surface_page_set_mask", boolean,
              {{"表面", page}, {"数据", byteKind, 32}});
    c.command(358, "平台更新表面图像", "e_surface_page_reload", boolean,
              {{"表面", page}, {"文件", string}});
    c.command(359, "平台创建帧图像", "e_surface_sprite_new", boolean,
              {{"精灵", sprite},
               {"屏幕", screen},
               {"文件", string},
               {"宽", integer},
               {"高", integer},
               {"帧数", integer},
               {"存储", integer}});
    c.command(360, "平台写入精灵参数", "e_surface_sprite_set", 0,
              {{"精灵", sprite}, {"项目", integer}, {"数值", real}});
    c.command(361, "平台读取精灵参数", "e_surface_sprite_get", real, {{"精灵", sprite}, {"项目", integer}});
    c.command(362, "平台设置精灵相邻项", "e_surface_sprite_link", 0,
              {{"精灵", sprite}, {"其他", sprite}, {"上一项", boolean}});
    c.command(363, "平台读取精灵相邻项", "e_surface_sprite_linked", sprite,
              {{"精灵", sprite}, {"上一项", boolean}});
    c.command(364, "平台帧图像相交", "e_surface_sprite_hit", boolean,
              {{"精灵", sprite}, {"其他", sprite}, {"像素", boolean}});
    c.command(365, "平台帧图像碰撞状态", "e_surface_sprite_state", boolean, {{"精灵", sprite}});
    c.command(366, "平台绘制帧图像", "e_surface_sprite_draw", boolean,
              {{"精灵", sprite}, {"表面", page}, {"横", integer}, {"纵", integer}, {"模式", integer}});
    c.command(367, "平台创建窗口声场", "e_surface_sound_new", boolean,
              {{"声场", audio}, {"组件", integer}, {"独占", boolean}});
    c.command(368, "平台启用空间声场", "e_surface_sound_enable", boolean, {{"声场", audio}});
    c.command(369, "平台声场输出能力", "e_surface_sound_ready", boolean, {{"声场", audio}});
    c.command(370, "平台声场后台播放", "e_surface_sound_background", boolean,
              {{"声场", audio}, {"允许", boolean}});
    c.command(371, "平台声场空间系数", "e_surface_sound_factors", boolean,
              {{"声场", audio}, {"多普勒", real}, {"衰减", real}, {"距离", real}});
    c.command(372, "平台声场听者方向", "e_surface_sound_listener", boolean,
              {{"声场", audio},
               {"横", real},
               {"竖", real},
               {"深", real},
               {"前横", real},
               {"前竖", real},
               {"前深", real},
               {"上横", real},
               {"上竖", real},
               {"上深", real},
               {"定向", boolean}});
    c.command(373, "平台声场左右音量", "e_surface_sound_volume", boolean,
              {{"声场", audio}, {"右", integer}, {"左", integer}});
    c.command(374, "平台声场单声道音量", "e_surface_sound_channel", integer,
              {{"声场", audio}, {"声道", integer}});
    c.command(375, "平台加载波形缓冲", "e_surface_wave_load", boolean,
              {{"缓冲", wave}, {"声场", audio}, {"文件", string}, {"数量", integer}});
    c.command(376, "平台播放波形缓冲", "e_surface_wave_play", boolean,
              {{"缓冲", wave},
               {"方式", integer},
               {"循环", integer},
               {"平衡", integer},
               {"音量", integer},
               {"频率", integer},
               {"横", integer},
               {"竖", integer},
               {"深", integer}});
    c.command(377, "平台停止波形缓冲", "e_surface_wave_stop", boolean, {{"缓冲", wave}});
    c.command(378, "平台写入波形参数", "e_surface_wave_set", 0,
              {{"缓冲", wave}, {"项目", integer}, {"值", integer}});
    c.command(379, "平台读取波形参数", "e_surface_wave_get", integer, {{"缓冲", wave}, {"项目", integer}});
    c.command(380, "平台波形播放状态", "e_surface_wave_playing", boolean, {{"缓冲", wave}});
    c.command(381, "平台波形投射方向", "e_surface_wave_cone", boolean,
              {{"缓冲", wave},
               {"横", real},
               {"竖", real},
               {"深", real},
               {"内角", integer},
               {"外角", integer},
               {"外部音量", integer}});
    c.command(382, "平台波形空间参数", "e_surface_wave_properties", boolean,
              {{"缓冲", wave},
               {"模式", integer},
               {"最近", real},
               {"最远", real},
               {"速度横", real},
               {"速度竖", real},
               {"速度深", real}});
    c.command(383, "平台启用空间波形", "e_surface_wave_enable", boolean, {{"缓冲", wave}});
}
} // namespace e::catalog
