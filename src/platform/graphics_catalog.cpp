#include "../libs/catalog.hpp"

namespace e::catalog {
void addGraphicsPlatform(Catalog &c) {
    constexpr Id real = 0x80000601, single = 0x80000501, byteKind = 0x80000101, callback = 0x80000006;
    c.command(220, "平台离屏设备", "e_graphics_offscreen", integer, {{"宽度", integer}, {"高度", integer}});
    c.command(221, "平台读取图形像素", "e_graphics_pixel", integer,
              {{"横坐标", integer}, {"纵坐标", integer}});
    c.command(222, "平台检查图形设备", "e_graphics_device_valid", boolean, {{"设备", integer}});
    c.command(223, "平台配置图形设备", "e_graphics_device_configure", boolean,
              {{"设备", integer}, {"双缓存", boolean}, {"深度位", integer}, {"模板位", integer}});
    c.command(224, "平台新建绘图环境", "e_graphics_context_new", integer, {{"设备", integer}});
    c.command(225, "平台切换绘图环境", "e_graphics_context_use", boolean,
              {{"设备", integer}, {"环境", integer}});
    c.command(226, "平台销毁绘图环境", "e_graphics_context_delete", boolean, {{"环境", integer}});
    c.command(227, "平台控件绘图设备", "e_graphics_device_open", integer, {{"组件", integer}});
    c.command(228, "平台绘图光标", "e_graphics_cursor", integer, {{"可见", boolean}});
    c.command(229, "平台释放绘图设备", "e_graphics_device_release", integer,
              {{"组件", integer}, {"设备", integer}});
    c.command(230, "平台单位变换", "e_graphics_identity", 0);
    c.command(231, "平台变换目标", "e_graphics_matrix_target", 0, {{"矩阵", integer}});
    c.command(232, "平台轴向变换", "e_graphics_transform", 0,
              {{"缩放", boolean}, {"横", real}, {"竖", real}, {"纵", real}});
    c.command(233, "平台轴角变换", "e_graphics_rotate", 0,
              {{"角度", real}, {"横", real}, {"竖", real}, {"纵", real}});
    c.command(234, "平台裁剪空间", "e_graphics_frustum", 0,
              {{"透视", boolean},
               {"左", real},
               {"右", real},
               {"下", real},
               {"上", real},
               {"近", real},
               {"远", real}});
    c.command(235, "平台绘图区域", "e_graphics_region", 0,
              {{"裁剪", boolean}, {"左", integer}, {"下", integer}, {"宽", integer}, {"高", integer}});
    c.command(236, "平台变换堆栈", "e_graphics_matrix_stack", 0, {{"保存", boolean}});
    c.command(237, "平台变换矩阵", "e_graphics_matrix", 0, {{"叠乘", boolean}, {"矩阵", real, 32}});
    c.command(238, "平台图元起始", "e_graphics_begin", 0, {{"拓扑", integer}});
    c.command(239, "平台图元完成", "e_graphics_end", 0);
    c.command(240, "平台提交顶点", "e_graphics_vertex", 0, {{"横", real}, {"竖", real}, {"纵", real}});
    c.command(241, "平台图元环绕", "e_graphics_front", 0, {{"方向", integer}});
    c.command(242, "平台用户裁剪面", "e_graphics_plane", 0, {{"索引", integer}, {"系数", real, 32}});
    c.command(243, "平台绘制面样式", "e_graphics_polygon", 0, {{"面", integer}, {"样式", integer}});
    c.command(244, "平台线条掩码", "e_graphics_line_mask", 0, {{"倍率", integer}, {"位图", integer}});
    c.command(245, "平台填充掩码", "e_graphics_fill_mask", 0, {{"位图", byteKind, 32}});
    c.command(246, "平台标记轮廓边", "e_graphics_edge", 0, {{"包含", boolean}});
    c.command(247, "平台采样质量", "e_graphics_hint", 0, {{"目标", integer}, {"优先级", integer}});
    c.command(248, "平台透明度比较", "e_graphics_alpha", 0, {{"函数", integer}, {"基准", real}});
    c.command(249, "平台颜色混合因子", "e_graphics_blend", 0, {{"前景", integer}, {"背景", integer}});
    c.command(250, "平台深度比较", "e_graphics_depth", 0, {{"函数", integer}});
    c.command(251, "平台模板比较", "e_graphics_stencil", 0,
              {{"函数", integer}, {"基准", integer}, {"掩码", integer}});
    c.command(252, "平台模板更新", "e_graphics_stencil_op", 0,
              {{"拒绝", integer}, {"遮挡", integer}, {"通过", integer}});
    c.command(253, "平台呈现绘图设备", "e_graphics_present", boolean, {{"设备", integer}});
    c.command(254, "平台提交绘制", "e_graphics_flush", 0, {{"等待", boolean}});
    c.command(255, "平台颜色累积运算", "e_graphics_accumulate", 0, {{"方式", integer}, {"因子", real}});
    c.command(256, "平台重置绘图缓存", "e_graphics_clear", 0, {{"掩码", integer}});
    c.command(257, "平台预置绘图颜色", "e_graphics_background", 0,
              {{"累计", boolean}, {"红", real}, {"绿", real}, {"蓝", real}, {"透明", real}});
    c.command(258, "平台预置绘图深度", "e_graphics_clear_depth", 0, {{"深度", real}});
    c.command(259, "平台预置绘图模板", "e_graphics_clear_stencil", 0, {{"模板", integer}});
    c.command(260, "平台绘图调色板索引", "e_graphics_index", 0, {{"背景", boolean}, {"索引", real}});
    c.command(261, "平台绘图顶点颜色", "e_graphics_color", 0,
              {{"红", real}, {"绿", real}, {"蓝", real}, {"透明", real}});
    c.command(262, "平台绘图功能开关", "e_graphics_enable", 0, {{"目标", integer}, {"启用", boolean}});
    c.command(263, "平台照明参数", "e_graphics_light", 0,
              {{"光源", integer}, {"属性", integer}, {"数值", single, 32}});
    c.command(264, "平台表面光学参数", "e_graphics_material", 0,
              {{"表面", integer}, {"属性", integer}, {"数值", single, 32}});
    c.command(265, "平台材质跟随颜色", "e_graphics_tracking", 0, {{"表面", integer}, {"属性", integer}});
    c.command(266, "平台雾化参数", "e_graphics_fog", 0, {{"属性", integer}, {"数值", single, 32}});
    c.command(267, "平台提交法线", "e_graphics_normal", 0, {{"横", real}, {"竖", real}, {"纵", real}});
    c.command(268, "平台着色插值", "e_graphics_shading", 0, {{"模式", integer}});
    c.command(269, "平台选取图形纹理", "e_graphics_bind_texture", 0,
              {{"目标", integer}, {"编号", integer}});
    c.command(270, "平台纹理属性", "e_graphics_texture_option", 0,
              {{"目标", integer}, {"属性", integer}, {"数值", single, 32}});
    c.command(271, "平台上传纹理", "e_graphics_texture_image", boolean,
              {{"目标", integer},
               {"层级", integer},
               {"分量", integer},
               {"宽度", integer},
               {"高度", integer},
               {"格式", integer},
               {"数据", binary}});
    c.command(272, "平台提交纹理位置", "e_graphics_texcoord", 0, {{"横", real}, {"竖", real}});
    c.command(273, "平台申请图形纹理", "e_graphics_generate_textures", 0,
              {{"数量", integer}, {"编号", integer, ref | 32}});
    c.command(274, "平台纹理生成规则", "e_graphics_texgen", 0,
              {{"分量", integer}, {"属性", integer}, {"参数", real, 32}});
    c.command(275, "平台读取纹理图像", "e_graphics_texture_file", boolean,
              {{"文件", string},
               {"TGA格式", boolean},
               {"透明色", integer},
               {"指定透明色", boolean},
               {"宽度", integer, ref},
               {"高度", integer, ref}});
    c.command(276, "平台录制绘图序列", "e_graphics_list_begin", 0, {{"编号", integer}, {"模式", integer}});
    c.command(277, "平台结束绘图序列", "e_graphics_list_end", 0);
    c.command(278, "平台申请绘图序列", "e_graphics_list_alloc", integer, {{"数量", integer}});
    c.command(279, "平台访问绘图序列", "e_graphics_list", boolean, {{"编号", integer}, {"执行", boolean}});
    c.command(280, "平台释放绘图序列", "e_graphics_list_delete", boolean,
              {{"起点", integer}, {"数量", integer}});
    c.command(281, "平台绘图序列基址", "e_graphics_list_base", boolean, {{"起点", integer}});
    c.command(282, "平台批量执行绘图序列", "e_graphics_lists", 0, {{"编号", integer, 32}});
    c.command(283, "平台光栅原点", "e_graphics_raster_pos", 0, {{"横", real}, {"竖", real}});
    c.command(284, "平台绘制单色位图", "e_graphics_bitmap", 0,
              {{"宽", integer},
               {"高", integer},
               {"左", real},
               {"下", real},
               {"右移", real},
               {"上移", real},
               {"数据", binary}});
    c.command(285, "平台绘图区复制", "e_graphics_copy", boolean,
              {{"左", integer}, {"下", integer}, {"宽", integer}, {"高", integer}, {"类型", integer}});
    c.command(286, "平台绘图行对齐", "e_graphics_alignment", 0, {{"字节", integer}});
    c.command(287, "平台光栅缩放", "e_graphics_zoom", boolean, {{"水平", real}, {"垂直", real}});
    c.command(288, "平台录制字体轮廓", "e_graphics_glyphs", boolean,
              {{"设备", integer},
               {"起始编码", integer},
               {"数量", integer},
               {"编号", integer},
               {"误差", real},
               {"厚度", real},
               {"填充", boolean}});
    c.command(289, "平台绘制旋转体", "e_graphics_revolve", 0,
              {{"线框", boolean},
               {"底半径", real},
               {"顶半径", real},
               {"高", real},
               {"经线", integer},
               {"纬线", integer}});
    c.command(290, "平台绘制球面", "e_graphics_sphere", 0,
              {{"线框", boolean}, {"半径", real}, {"经线", integer}, {"纬线", integer}});
    c.command(
        291, "平台绘制环面", "e_graphics_torus", 0,
        {{"线框", boolean}, {"管半径", real}, {"环半径", real}, {"侧边", integer}, {"环数", integer}});
    c.command(292, "平台绘制正多面体", "e_graphics_solid", 0,
              {{"线框", boolean}, {"面数", integer}, {"棱长", real}});
    c.command(293, "平台取绘图错误", "e_graphics_error", string);
    c.command(294, "平台观察空间", "e_graphics_look_at", 0,
              {{"眼横", real},
               {"眼竖", real},
               {"眼纵", real},
               {"中横", real},
               {"中竖", real},
               {"中纵", real},
               {"上横", real},
               {"上竖", real},
               {"上纵", real}});
    c.command(295, "平台导入三维网格", "e_graphics_mesh_file", boolean,
              {{"文件", string}, {"序列", integer}, {"纹理", integer, ref | 32}});
    c.command(296, "平台绘图笔径", "e_graphics_diameter", boolean, {{"点", boolean}, {"尺寸", real}});
    c.command(297, "平台曲面控制网", "e_graphics_control_net", integer,
              {{"曲面", boolean},
               {"起点U", real},
               {"终点U", real},
               {"列数", integer},
               {"起点V", real},
               {"终点V", real},
               {"坐标", real, 32}});
    c.command(298, "平台参数顶点", "e_graphics_evaluate", 0,
              {{"曲面", boolean}, {"横", real}, {"竖", real}});
    c.command(299, "平台参数网格", "e_graphics_grid", 0,
              {{"曲面", boolean},
               {"横数", integer},
               {"横起", real},
               {"横止", real},
               {"竖数", integer},
               {"竖起", real},
               {"竖止", real}});
    c.command(300, "平台绘制参数网格", "e_graphics_mesh", 0,
              {{"曲面", boolean},
               {"模式", integer},
               {"左", integer},
               {"右", integer},
               {"下", integer},
               {"上", integer}});
    c.command(301, "平台查询图形纹理", "e_graphics_texture_valid", boolean, {{"编号", integer}});
    c.command(302, "平台释放图形纹理", "e_graphics_delete_textures", integer,
              {{"数量", integer}, {"纹理", integer, 32}});
    c.command(303, "平台拾取标记栈", "e_graphics_pick_stack", integer,
              {{"操作", integer}, {"标识", integer}});
    c.command(304, "平台拾取图元", "e_graphics_pick", integer,
              {{"横", integer},
               {"竖", integer},
               {"宽", integer},
               {"高", integer},
               {"绘图", callback},
               {"结果", integer, ref | 32}});
    c.command(305, "平台变换点坐标", "e_graphics_project", boolean,
              {{"逆变换", boolean},
               {"横", real},
               {"竖", real},
               {"纵", real},
               {"结果横", real, ref},
               {"结果竖", real, ref},
               {"结果纵", real, ref}});
}
} // namespace e::catalog
