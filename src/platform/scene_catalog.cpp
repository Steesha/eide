#include "../libs/catalog.hpp"

namespace e::catalog {
void addScenePlatform(Catalog &c) {
    constexpr Id single = 0x80000501;
    constexpr Id any = 0x80000000;
    Id objectTypes[41]{};
    auto object = [&](const char *name, const char *factory, const char *members = "") {
        Id type = c.object(name, factory);
        if (*members) {
            c.props[type] = Str::fromUtf8(members).split('|');
            for (const auto &member : std::as_const(c.props[type])) {
                c.propTypes[type] << "小数型";
                c.writableProperties[type].insert(member);
            }
        }
        return type;
    };
    objectTypes[2] = object("平台三维向量", "e_scene_new_2", "X|Y|Z");
    objectTypes[3] = object("平台四维向量", "e_scene_new_3", "X|Y|Z|W");
    objectTypes[4] = object("平台变换矩阵", "e_scene_new_4",
                            "_11|_12|_13|_14|_21|_22|_23|_24|_31|_32|_33|_34|_41|_42|_43|_44");
    objectTypes[5] = object("平台平面", "e_scene_new_5", "a|b|c|d");
    objectTypes[8] = object("平台三维页面", "e_scene_new_8");
    objectTypes[9] = object("平台设备", "e_scene_new_9");
    objectTypes[14] = object("平台资源", "e_scene_new_14");
    objectTypes[15] = object("平台纹理", "e_scene_new_15");
    objectTypes[16] = object("平台基础纹理", "e_scene_new_16");
    objectTypes[17] = object("平台立体纹理", "e_scene_new_17");
    objectTypes[18] = object("平台立方体纹理", "e_scene_new_18");
    objectTypes[19] = object("平台顶点缓冲", "e_scene_new_19");
    objectTypes[21] = object("平台顶点着色器", "e_scene_new_21");
    objectTypes[23] = object("平台顶点声明", "e_scene_new_23");
    objectTypes[24] = object("平台索引缓冲", "e_scene_new_24");
    objectTypes[26] = object("平台模型", "e_scene_new_26");
    objectTypes[32] = object("平台状态块", "e_scene_new_32");
    objectTypes[33] = object("平台交换链", "e_scene_new_33");
    objectTypes[37] = object("平台立体", "e_scene_new_37");
    objectTypes[39] = object("平台像素着色器", "e_scene_new_39");
    const auto matrix = objectTypes[4];
    c.command(1300, "平台小数位表示", "e_scene_float_bits", integer, {{"数值", single}});
    c.command(1301, "平台矩阵行列式值", "e_scene_determinant", single, {{"矩阵", matrix}});
    c.command(1302, "平台矩阵求逆", "e_scene_inverse", matrix, {{"矩阵", matrix}});
    c.command(902, "平台资源_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[14]}, {"全局唯一标识符", any, recordArgument}});
    c.command(903, "平台资源_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[14]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(904, "平台资源_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[14]}, {"设备", objectTypes[9]}});
    c.command(905, "平台资源_取级数", "e_scene_levels", integer, {{"实例", objectTypes[14]}});
    c.command(906, "平台资源_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[14]}});
    c.command(907, "平台资源_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[14]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(908, "平台资源_取类型", "e_scene_type", integer, {{"实例", objectTypes[14]}});
    c.command(909, "平台资源_预加载", "e_scene_preload", 0, {{"实例", objectTypes[14]}});
    c.command(910, "平台资源_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[14]}, {"优先级", integer}});
    c.command(913, "平台基础纹理_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[16]}, {"全局唯一标识符", any, recordArgument}});
    c.command(914, "平台基础纹理_生成多纹理子级别", "e_scene_mips", 0, {{"实例", objectTypes[16]}});
    c.command(915, "平台基础纹理_取过滤类型", "e_scene_filter", integer, {{"实例", objectTypes[16]}});
    c.command(916, "平台基础纹理_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[16]}, {"设备", objectTypes[9]}});
    c.command(917, "平台基础纹理_取级数", "e_scene_levels", integer, {{"实例", objectTypes[16]}});
    c.command(918, "平台基础纹理_取精细级别", "e_scene_lod", integer, {{"实例", objectTypes[16]}});
    c.command(919, "平台基础纹理_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[16]}});
    c.command(920, "平台基础纹理_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[16]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(921, "平台基础纹理_取类型", "e_scene_type", integer, {{"实例", objectTypes[16]}});
    c.command(922, "平台基础纹理_预加载", "e_scene_preload", 0, {{"实例", objectTypes[16]}});
    c.command(923, "平台基础纹理_置过滤类型", "e_scene_set_filter", boolean,
              {{"实例", objectTypes[16]}, {"过滤类型", integer}});
    c.command(924, "平台基础纹理_置精细级别", "e_scene_set_lod", integer,
              {{"实例", objectTypes[16]}, {"精细级别", integer}});
    c.command(925, "平台基础纹理_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[16]}, {"优先级", integer}});
    c.command(926, "平台基础纹理_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[16]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(929, "平台立方体纹理_增加脏区域", "e_scene_cube_dirty", boolean,
              {{"实例", objectTypes[18]}, {"哪一面", integer}, {"区域", any, recordArgument}});
    c.command(930, "平台立方体纹理_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[18]}, {"全局唯一标识符", any, recordArgument}});
    c.command(931, "平台立方体纹理_生成多纹理子级别", "e_scene_mips", 0, {{"实例", objectTypes[18]}});
    c.command(932, "平台立方体纹理_取过滤类型", "e_scene_filter", integer, {{"实例", objectTypes[18]}});
    c.command(
        933, "平台立方体纹理_取立方体面页面", "e_scene_cube_page", boolean,
        {{"实例", objectTypes[18]}, {"哪一面", integer}, {"级别", integer}, {"页面", objectTypes[8]}});
    c.command(934, "平台立方体纹理_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[18]}, {"设备", objectTypes[9]}});
    c.command(935, "平台立方体纹理_取级数", "e_scene_levels", integer, {{"实例", objectTypes[18]}});
    c.command(936, "平台立方体纹理_取级别信息", "e_scene_texture_info", boolean,
              {{"实例", objectTypes[18]}, {"级别", integer}, {"信息", any, recordArgument}});
    c.command(937, "平台立方体纹理_取精细级别", "e_scene_lod", integer, {{"实例", objectTypes[18]}});
    c.command(938, "平台立方体纹理_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[18]}});
    c.command(939, "平台立方体纹理_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[18]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(940, "平台立方体纹理_取类型", "e_scene_type", integer, {{"实例", objectTypes[18]}});
    c.command(941, "平台立方体纹理_预加载", "e_scene_preload", 0, {{"实例", objectTypes[18]}});
    c.command(942, "平台立方体纹理_置过滤类型", "e_scene_set_filter", boolean,
              {{"实例", objectTypes[18]}, {"过滤类型", integer}});
    c.command(943, "平台立方体纹理_置精细级别", "e_scene_set_lod", integer,
              {{"实例", objectTypes[18]}, {"精细级别", integer}});
    c.command(944, "平台立方体纹理_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[18]}, {"优先级", integer}});
    c.command(945, "平台立方体纹理_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[18]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(946, "平台立方体纹理_写入数据", "e_scene_cube_write", boolean,
              {{"实例", objectTypes[18]},
               {"哪一面", integer},
               {"级别", integer},
               {"区域", any, recordArgument},
               {"数据", binary}});
    c.command(947, "平台立方体纹理_读出数据", "e_scene_cube_read", boolean,
              {{"实例", objectTypes[18]},
               {"哪一面", integer},
               {"级别", integer},
               {"区域", any, recordArgument},
               {"数据", binary, ref}});
    c.command(950, "平台索引缓冲_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[24]}, {"全局唯一标识符", any, recordArgument}});
    c.command(951, "平台索引缓冲_取索引信息", "e_scene_index_info", boolean,
              {{"实例", objectTypes[24]}, {"信息", any, recordArgument}});
    c.command(952, "平台索引缓冲_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[24]}, {"设备", objectTypes[9]}});
    c.command(953, "平台索引缓冲_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[24]}});
    c.command(954, "平台索引缓冲_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[24]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(955, "平台索引缓冲_取类型", "e_scene_type", integer, {{"实例", objectTypes[24]}});
    c.command(956, "平台索引缓冲_预加载", "e_scene_preload", 0, {{"实例", objectTypes[24]}});
    c.command(957, "平台索引缓冲_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[24]}, {"优先级", integer}});
    c.command(958, "平台索引缓冲_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[24]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(959, "平台索引缓冲_写入数据", "e_scene_index_write", boolean,
              {{"实例", objectTypes[24]}, {"偏移", integer}, {"大小", binary}, {"数据", binary}});
    c.command(960, "平台索引缓冲_读出数据", "e_scene_buffer_read", boolean,
              {{"实例", objectTypes[24]}, {"偏移", integer}, {"大小", binary}, {"数据", binary, ref}});
    c.command(963, "平台纹理_增加脏区域", "e_scene_dirty", boolean,
              {{"实例", objectTypes[15]}, {"区域", any, recordArgument}});
    c.command(964, "平台纹理_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[15]}, {"全局唯一标识符", any, recordArgument}});
    c.command(965, "平台纹理_生成多纹理子级别", "e_scene_mips", 0, {{"实例", objectTypes[15]}});
    c.command(966, "平台纹理_取过滤类型", "e_scene_filter", integer, {{"实例", objectTypes[15]}});
    c.command(967, "平台纹理_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[15]}, {"设备", objectTypes[9]}});
    c.command(968, "平台纹理_取级数", "e_scene_levels", integer, {{"实例", objectTypes[15]}});
    c.command(969, "平台纹理_取级别信息", "e_scene_texture_info", boolean,
              {{"实例", objectTypes[15]}, {"级别", integer}, {"信息", any, recordArgument}});
    c.command(970, "平台纹理_取精细级别", "e_scene_lod", integer, {{"实例", objectTypes[15]}});
    c.command(971, "平台纹理_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[15]}});
    c.command(972, "平台纹理_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[15]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(973, "平台纹理_取级别页面", "e_scene_level_page", boolean,
              {{"实例", objectTypes[15]}, {"级别", integer}, {"页面", objectTypes[8]}});
    c.command(974, "平台纹理_取类型", "e_scene_type", integer, {{"实例", objectTypes[15]}});
    c.command(
        975, "平台纹理_写入数据", "e_scene_texture_write", boolean,
        {{"实例", objectTypes[15]}, {"级别", integer}, {"区域", any, recordArgument}, {"数据", binary}});
    c.command(976, "平台纹理_读出数据", "e_scene_texture_read", boolean,
              {{"实例", objectTypes[15]},
               {"级别", integer},
               {"区域", any, recordArgument},
               {"数据", binary, ref}});
    c.command(979, "平台顶点缓冲_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[19]}, {"全局唯一标识符", any, recordArgument}});
    c.command(980, "平台顶点缓冲_取缓冲信息", "e_scene_vertex_info", boolean,
              {{"实例", objectTypes[19]}, {"信息", any, recordArgument}});
    c.command(981, "平台顶点缓冲_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[19]}, {"设备", objectTypes[9]}});
    c.command(982, "平台顶点缓冲_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[19]}});
    c.command(983, "平台顶点缓冲_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[19]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(984, "平台顶点缓冲_取类型", "e_scene_type", integer, {{"实例", objectTypes[19]}});
    c.command(985, "平台顶点缓冲_预加载", "e_scene_preload", 0, {{"实例", objectTypes[19]}});
    c.command(986, "平台顶点缓冲_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[19]}, {"优先级", integer}});
    c.command(987, "平台顶点缓冲_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[19]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(988, "平台顶点缓冲_写入数据", "e_scene_buffer_write", boolean,
              {{"实例", objectTypes[19]}, {"偏移", integer}, {"数据", binary}});
    c.command(989, "平台顶点缓冲_读出数据", "e_scene_buffer_read", boolean,
              {{"实例", objectTypes[19]}, {"偏移", integer}, {"大小", binary}, {"数据", binary, ref}});
    c.command(992, "平台立体_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[37]}, {"全局唯一标识符", any, recordArgument}});
    c.command(993, "平台立体_取父容器", "e_scene_volume_parent", boolean,
              {{"实例", objectTypes[37]}, {"父容器", objectTypes[17]}});
    c.command(994, "平台立体_取信息", "e_scene_volume_info", boolean,
              {{"实例", objectTypes[37]}, {"立体信息", any, recordArgument}});
    c.command(995, "平台立体_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[37]}, {"设备", objectTypes[9]}});
    c.command(996, "平台立体_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[37]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(997, "平台立体_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[37]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(998, "平台立体_写入数据", "e_scene_box_write", boolean,
              {{"实例", objectTypes[37]}, {"立体区域", any, recordArgument}, {"数据", binary}});
    c.command(999, "平台立体_读出数据", "e_scene_box_read", boolean,
              {{"实例", objectTypes[37]}, {"立体区域", any, recordArgument}, {"数据", binary, ref}});
    c.command(1002, "平台立体纹理_增加脏区域", "e_scene_volume_dirty", boolean,
              {{"实例", objectTypes[17]}, {"立体空间", any, recordArgument}});
    c.command(1003, "平台立体纹理_释放私有数据", "e_scene_drop_metadata", boolean,
              {{"实例", objectTypes[17]}, {"全局唯一标识符", any, recordArgument}});
    c.command(1004, "平台立体纹理_生成多纹理子级别", "e_scene_mips", 0, {{"实例", objectTypes[17]}});
    c.command(1005, "平台立体纹理_取过滤类型", "e_scene_filter", integer, {{"实例", objectTypes[17]}});
    c.command(1006, "平台立体纹理_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[17]}, {"设备", objectTypes[9]}});
    c.command(1007, "平台立体纹理_取级数", "e_scene_levels", integer, {{"实例", objectTypes[17]}});
    c.command(1008, "平台立体纹理_取级别信息", "e_scene_volume_level_info", boolean,
              {{"实例", objectTypes[17]}, {"级别", integer}, {"立体信息", any, recordArgument}});
    c.command(1009, "平台立体纹理_取精细级别", "e_scene_lod", integer, {{"实例", objectTypes[17]}});
    c.command(1010, "平台立体纹理_取优先级", "e_scene_priority", integer, {{"实例", objectTypes[17]}});
    c.command(1011, "平台立体纹理_取私有数据", "e_scene_get_metadata", boolean,
              {{"实例", objectTypes[17]}, {"全局唯一标识符", any, recordArgument}, {"数据", binary, ref}});
    c.command(1012, "平台立体纹理_取类型", "e_scene_type", integer, {{"实例", objectTypes[17]}});
    c.command(1013, "平台立体纹理_取级别立体", "e_scene_volume_view", boolean,
              {{"实例", objectTypes[17]}, {"级别", integer}, {"立体", objectTypes[37]}});
    c.command(1014, "平台立体纹理_预加载", "e_scene_preload", 0, {{"实例", objectTypes[17]}});
    c.command(1015, "平台立体纹理_置过滤类型", "e_scene_set_filter", boolean,
              {{"实例", objectTypes[17]}, {"过滤类型", integer}});
    c.command(1016, "平台立体纹理_置精细级别", "e_scene_set_lod", integer,
              {{"实例", objectTypes[17]}, {"精细级别", integer}});
    c.command(1017, "平台立体纹理_置优先级", "e_scene_set_priority", integer,
              {{"实例", objectTypes[17]}, {"优先级", integer}});
    c.command(1018, "平台立体纹理_置私有数据", "e_scene_set_metadata", boolean,
              {{"实例", objectTypes[17]},
               {"全局唯一标识符", any, recordArgument},
               {"数据", binary},
               {"标志", integer, optional}});
    c.command(1019, "平台立体纹理_写入数据", "e_scene_volume_write", boolean,
              {{"实例", objectTypes[17]},
               {"级别", integer},
               {"立体区域", any, recordArgument},
               {"数据", binary}});
    c.command(1020, "平台立体纹理_读出数据", "e_scene_volume_read", boolean,
              {{"实例", objectTypes[17]},
               {"级别", integer},
               {"立体区域", any, recordArgument},
               {"数据", binary, ref}});
    c.command(1023, "平台顶点声明_取声明", "e_scene_decl_parts", boolean,
              {{"实例", objectTypes[23]}, {"声明", any, recordArgument | 32}});
    c.command(1024, "平台顶点声明_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[23]}, {"设备", objectTypes[9]}});
    c.command(1034, "平台设备_设置纹理", "e_scene_set_texture", boolean,
              {{"实例", objectTypes[9]}, {"纹理层", integer}, {"纹理", objectTypes[15]}});
    c.command(
        1038, "平台三维页面_取页面信息", "e_scene_surface_valid", boolean,
        {{"实例", objectTypes[8]}, {"锁定类型", integer}, {"矩形区域", any, recordArgument | optional}});
    c.command(1039, "平台三维页面_锁定页面", "e_scene_surface_lock", boolean,
              {{"实例", objectTypes[8]},
               {"锁定类型", integer},
               {"矩形区域", any, recordArgument | optional},
               {"结果", any, recordArgument}});
    c.command(1040, "平台三维页面_页面解锁", "e_scene_surface_unlock", boolean, {{"实例", objectTypes[8]}});
    c.command(1044, "平台设备_创建设备", "e_scene_create", boolean,
              {{"实例", objectTypes[9]},
               {"设备参数", any, recordArgument},
               {"窗口句柄", integer},
               {"设备类型", integer},
               {"设备创建行为", integer}});
    c.command(1045, "平台设备_设置灯光", "e_scene_set_light", boolean,
              {{"实例", objectTypes[9]}, {"索引", integer}, {"灯光", any, recordArgument}});
    c.command(1046, "平台设备_启用灯光", "e_scene_enable_light", boolean,
              {{"实例", objectTypes[9]}, {"索引", integer}, {"启用或禁用", boolean}});
    c.command(1047, "平台设备_设置材质", "e_scene_set_material", boolean,
              {{"实例", objectTypes[9]}, {"材质", any, recordArgument}});
    c.command(1048, "平台设备_清除后台缓冲", "e_scene_clear", boolean,
              {{"实例", objectTypes[9]},
               {"清除标志", integer},
               {"渲染目标页面颜色", integer},
               {"深度缓冲值", single, optional},
               {"复制缓冲", integer, optional},
               {"矩形", any, recordArgument | optional}});
    c.command(1049, "平台设备_开始场景", "e_scene_begin", boolean, {{"实例", objectTypes[9]}});
    c.command(1050, "平台设备_结束场景", "e_scene_end", boolean, {{"实例", objectTypes[9]}});
    c.command(1051, "平台设备_交换页面", "e_scene_present", boolean,
              {{"实例", objectTypes[9]},
               {"源矩形", any, recordArgument | optional},
               {"目的矩形", any, recordArgument | optional},
               {"目标窗口", integer, optional}});
    c.command(1052, "平台设备_创建顶点缓冲", "e_scene_new_vertices", boolean,
              {{"实例", objectTypes[9]},
               {"缓冲区大小", integer},
               {"用途", integer},
               {"灵活顶点格式", integer},
               {"内存池类型", integer},
               {"顶点缓冲", objectTypes[19]}});
    c.command(1053, "平台设备_渲染图元", "e_scene_draw", boolean,
              {{"实例", objectTypes[9]},
               {"图元类型", integer},
               {"第一个顶点序号", integer},
               {"图元个数", integer}});
    c.command(1054, "平台设备_渲染索引图元", "e_scene_draw_indexed", boolean,
              {{"实例", objectTypes[9]},
               {"灵活的向量格式", integer},
               {"索引缓冲偏移量", integer},
               {"最小顶点索引值", integer},
               {"顶点个数", integer},
               {"索引起始位置", integer},
               {"图元个数", integer}});
    c.command(1055, "平台设备_置源数据流", "e_scene_stream", boolean,
              {{"实例", objectTypes[9]},
               {"数据流", integer},
               {"绑定的顶点缓冲", objectTypes[19]},
               {"顶点数据大小", integer},
               {"流组件大小", integer}});
    c.command(1056, "平台设备_置灵活顶点格式", "e_scene_set_fvf", boolean,
              {{"实例", objectTypes[9]}, {"灵活的向量格式", integer}});
    c.command(1057, "平台设备_置渲染状态", "e_scene_set_render", boolean,
              {{"实例", objectTypes[9]}, {"渲染状态", integer}, {"渲染状态值", integer}});
    c.command(1058, "平台设备_置变换矩阵", "e_scene_set_transform", boolean,
              {{"实例", objectTypes[9]}, {"变换状态", integer}, {"矩阵", objectTypes[4]}});
    c.command(1060, "平台设备_置纹理调色板", "e_scene_set_palette", boolean,
              {{"实例", objectTypes[9]}, {"调色板号", integer}});
    c.command(1061, "平台设备_置光标位置", "e_scene_move_cursor", 0,
              {{"实例", objectTypes[9]},
               {"X坐标", integer},
               {"Y坐标", integer},
               {"更新选项", integer, optional}});
    c.command(1062, "平台设备_置光标属性", "e_scene_set_cursor", boolean,
              {{"实例", objectTypes[9]},
               {"热区偏移X坐标", integer},
               {"热区偏移Y坐标", integer},
               {"光标位图页面", objectTypes[8]}});
    c.command(1063, "平台设备_置Z模板缓冲页面", "e_scene_set_depth", boolean,
              {{"实例", objectTypes[9]},
               {"Z模板缓冲页面", objectTypes[8], optional},
               {"提供Z模板缓冲页面", boolean}});
    c.command(1065, "平台设备_置索引缓冲", "e_scene_set_indices", boolean,
              {{"实例", objectTypes[9]}, {"索引缓冲", objectTypes[24]}});
    c.command(1066, "平台设备_置曲面表面模式", "e_scene_patches", boolean,
              {{"实例", objectTypes[9]}, {"曲面段个数", single, optional}});
    c.command(1067, "平台设备_置调色板单元", "e_scene_palette_entry", boolean,
              {{"实例", objectTypes[9]}, {"调色板序号", integer}, {"调色板单元", any, recordArgument}});
    c.command(1068, "平台设备_置渲染对象", "e_scene_set_target", boolean,
              {{"实例", objectTypes[9]}, {"渲染对象索引", integer}, {"渲染对象页面", objectTypes[8]}});
    c.command(1069, "平台设备_置取样器状态", "e_scene_set_sampler", boolean,
              {{"实例", objectTypes[9]},
               {"取样器索引", integer},
               {"取样器状态类型", integer},
               {"状态值", integer}});
    c.command(1070, "平台设备_置顶点处理模式", "e_scene_set_processing", boolean,
              {{"实例", objectTypes[9]}, {"顶点处理模式", integer}});
    c.command(1071, "平台设备_置纹理层状态", "e_scene_set_stage", boolean,
              {{"实例", objectTypes[9]}, {"索引", integer}, {"类型", integer}, {"值", integer}});
    c.command(1072, "平台设备_取设备特性", "e_scene_caps", boolean,
              {{"实例", objectTypes[9]}, {"设备特性", any, recordArgument}});
    c.command(1073, "平台设备_取后台缓冲页面", "e_scene_back", boolean,
              {{"实例", objectTypes[9]},
               {"交换链标识", integer},
               {"后台缓冲序号", integer},
               {"后台缓冲页面", objectTypes[8]}});
    c.command(1074, "平台设备_取深度缓冲页面", "e_scene_depth", boolean,
              {{"实例", objectTypes[9]}, {"深度缓冲页面", objectTypes[8]}});
    c.command(1075, "平台设备_取显示模式", "e_scene_mode", boolean,
              {{"实例", objectTypes[9]}, {"交换链标识", integer}, {"显示模式", any, recordArgument}});
    c.command(1076, "平台设备_复制前台缓冲页面", "e_scene_copy_front", boolean,
              {{"实例", objectTypes[9]}, {"交换链标识", integer}, {"目标页面", objectTypes[8]}});
    c.command(1077, "平台设备_取灵活顶点格式", "e_scene_fvf", integer, {{"实例", objectTypes[9]}});
    c.command(1078, "平台设备_取灯光", "e_scene_get_light", boolean,
              {{"实例", objectTypes[9]}, {"索引", integer}, {"灯光", any, recordArgument}});
    c.command(1079, "平台设备_取灯光状态", "e_scene_light_enabled", boolean,
              {{"实例", objectTypes[9]}, {"灯光序号", integer}});
    c.command(1080, "平台设备_取材质", "e_scene_get_material", boolean,
              {{"实例", objectTypes[9]}, {"材质", any, recordArgument}});
    c.command(1081, "平台设备_取渲染状态", "e_scene_get_render", integer,
              {{"实例", objectTypes[9]}, {"渲染状态", integer}});
    c.command(1082, "平台设备_取渲染目标页面", "e_scene_target", boolean,
              {{"实例", objectTypes[9]}, {"渲染目标序号", integer}, {"渲染目标页面", objectTypes[8]}});
    c.command(1083, "平台设备_取顶点处理模式", "e_scene_processing", integer, {{"实例", objectTypes[9]}});
    c.command(1084, "平台设备_取变换矩阵", "e_scene_get_transform", boolean,
              {{"实例", objectTypes[9]}, {"变换状态", integer}, {"矩阵", objectTypes[4]}});
    c.command(1086, "平台设备_取视见区", "e_scene_viewport", boolean,
              {{"实例", objectTypes[9]}, {"视见区", any, recordArgument}});
    c.command(1087, "平台设备_取纹理", "e_scene_get_texture", boolean,
              {{"实例", objectTypes[9]}, {"纹理层标识", integer}, {"纹理", objectTypes[16]}});
    c.command(1088, "平台设备_显示光标", "e_scene_cursor", boolean,
              {{"实例", objectTypes[9]}, {"是否显示", boolean}});
    c.command(1089, "平台设备_拉伸块复制", "e_scene_stretch", boolean,
              {{"实例", objectTypes[9]},
               {"源页面", objectTypes[8]},
               {"源矩形区域", any, recordArgument | optional},
               {"目的页面", objectTypes[8]},
               {"目的矩形区域", any, recordArgument | optional},
               {"过滤器类型", integer}});
    c.command(1090, "平台设备_测试协作等级状态", "e_scene_cooperative", integer,
              {{"实例", objectTypes[9]}});
    c.command(1091, "平台设备_块复制", "e_scene_blit", boolean,
              {{"实例", objectTypes[9]},
               {"源页面", objectTypes[8]},
               {"源矩形区域", any, recordArgument | optional},
               {"目的页面", objectTypes[8]},
               {"横坐标", integer, optional},
               {"纵坐标", integer, optional}});
    c.command(1092, "平台设备_创建新状态块", "e_scene_state", boolean,
              {{"实例", objectTypes[9]}, {"状态信息类型", integer}, {"状态块句柄", objectTypes[32]}});
    c.command(1093, "平台设备_开始记录状态块", "e_scene_start_state", boolean, {{"实例", objectTypes[9]}});
    c.command(1094, "平台设备_结束记录状态块", "e_scene_end_state", boolean,
              {{"实例", objectTypes[9]}, {"状态块句柄", objectTypes[32]}});
    c.command(1095, "平台设备_填充颜色", "e_scene_fill", boolean,
              {{"实例", objectTypes[9]},
               {"页面", objectTypes[8]},
               {"颜色", integer},
               {"矩形区域", any, recordArgument | optional}});
    c.command(
        1096, "平台设备_创建附加交换链", "e_scene_new_chain", boolean,
        {{"实例", objectTypes[9]}, {"设备参数", any, recordArgument}, {"附加交换链", objectTypes[33]}});
    c.command(1098, "平台设备_创建索引缓冲", "e_scene_new_indices", boolean,
              {{"实例", objectTypes[9]},
               {"长度", integer},
               {"资源用途", integer},
               {"内存池类型", integer},
               {"索引缓冲", objectTypes[24]}});
    c.command(1099, "平台设备_创建离屏页面", "e_scene_offscreen", boolean,
              {{"实例", objectTypes[9]},
               {"宽度", integer},
               {"高度", integer},
               {"页面格式", integer},
               {"内存池类型", integer},
               {"页面", objectTypes[8]}});
    c.command(1100, "平台设备_创建渲染目标页面", "e_scene_render_target", boolean,
              {{"实例", objectTypes[9]},
               {"页面宽度", integer},
               {"页面高度", integer},
               {"格式", integer},
               {"多重采样类型", integer},
               {"多重采样质量等级", integer},
               {"可锁定", boolean},
               {"页面", objectTypes[8]}});
    c.command(
        1101, "平台设备_创建顶点着色器声明", "e_scene_new_decl", boolean,
        {{"实例", objectTypes[9]}, {"顶点成员", any, recordArgument}, {"顶点着色器声明", objectTypes[23]}});
    c.command(1102, "平台设备_置顶点着色器声明", "e_scene_set_decl", boolean,
              {{"实例", objectTypes[9]}, {"顶点着色器声明", objectTypes[23]}});
    c.command(1103, "平台设备_取顶点着色器声明", "e_scene_get_decl", boolean,
              {{"实例", objectTypes[9]}, {"顶点着色器声明", objectTypes[23]}});
    c.command(1104, "平台设备_重置", "e_scene_reset", boolean,
              {{"实例", objectTypes[9]},
               {"设备参数", any, recordArgument | optional},
               {"提供设备参数", boolean}});
    c.command(1105, "平台设备_验证纹理和渲染状态", "e_scene_validate", integer, {{"实例", objectTypes[9]}});
    c.command(1106, "平台设备_创建纹理", "e_scene_new_texture", boolean,
              {{"实例", objectTypes[9]},
               {"宽度", integer},
               {"高度", integer},
               {"级数", integer},
               {"资源用途", integer},
               {"页面格式", integer},
               {"内存池类型", integer},
               {"纹理", objectTypes[15]}});
    c.command(1107, "平台设备_创建立方体纹理", "e_scene_new_cube", boolean,
              {{"实例", objectTypes[9]},
               {"边缘宽度", integer},
               {"级数", integer},
               {"资源用途", integer},
               {"页面格式", integer},
               {"内存池类型", integer},
               {"立方体纹理", objectTypes[18]}});
    c.command(1108, "平台设备_创建立体纹理", "e_scene_new_volume", boolean,
              {{"实例", objectTypes[9]},
               {"宽度", integer},
               {"高度", integer},
               {"深度", integer},
               {"级数", integer},
               {"资源用途", integer},
               {"页面格式", integer},
               {"内存池类型", integer},
               {"立体纹理", objectTypes[17]}});
    c.command(1109, "平台设备_修改变换矩阵公式", "e_scene_multiply", boolean,
              {{"实例", objectTypes[9]}, {"变换状态", integer}, {"矩阵", objectTypes[4]}});
    c.command(1110, "平台设备_创建顶点着色器", "e_scene_vertex_shader", boolean,
              {{"实例", objectTypes[9]}, {"顶点着色器文件", string}, {"顶点着色器", objectTypes[21]}});
    c.command(1111, "平台设备_置顶点着色器常量", "e_scene_vertex_values", boolean,
              {{"实例", objectTypes[9]},
               {"注册编号", integer},
               {"常量数组", single, 32},
               {"四维向量个数", integer}});
    c.command(1112, "平台设备_置顶点着色器常量1", "e_scene_vertex_matrix", boolean,
              {{"实例", objectTypes[9]},
               {"注册编号", integer},
               {"常量数据", objectTypes[4]},
               {"四维向量个数", integer}});
    c.command(1113, "平台设备_置顶点着色器", "e_scene_set_vertex_shader", boolean,
              {{"实例", objectTypes[9]}, {"顶点着色器", objectTypes[21]}});
    c.command(1114, "平台设备_取顶点着色器", "e_scene_get_vertex_shader", boolean,
              {{"实例", objectTypes[9]}, {"顶点着色器", objectTypes[21]}});
    c.command(1115, "平台设备_创建像素着色器", "e_scene_pixel_shader", boolean,
              {{"实例", objectTypes[9]}, {"像素着色器文件", string}, {"像素着色器", objectTypes[39]}});
    c.command(1116, "平台设备_置像素着色器常量", "e_scene_pixel_values", boolean,
              {{"实例", objectTypes[9]},
               {"注册编号", integer},
               {"常量数组", single, 32},
               {"四维向量个数", integer}});
    c.command(1117, "平台设备_置像素着色器常量1", "e_scene_pixel_matrix", boolean,
              {{"实例", objectTypes[9]},
               {"注册编号", integer},
               {"常量数据", objectTypes[4]},
               {"四维向量个数", integer}});
    c.command(1118, "平台设备_置像素着色器", "e_scene_set_pixel_shader", boolean,
              {{"实例", objectTypes[9]}, {"像素着色器", objectTypes[39]}});
    c.command(1119, "平台设备_取像素着色器", "e_scene_get_pixel_shader", boolean,
              {{"实例", objectTypes[9]}, {"像素着色器", objectTypes[39]}});
    c.command(1120, "平台设备_取适配器数量", "e_scene_adapters", integer, {{"实例", objectTypes[9]}});
    c.command(1121, "平台设备_取适配器模式列表", "e_scene_enum_mode", boolean,
              {{"实例", objectTypes[9]},
               {"适配器序号", integer},
               {"像素格式", integer},
               {"取到的模式", any, recordArgument}});
    c.command(
        1122, "平台设备_取当前显示模式", "e_scene_current_mode", boolean,
        {{"实例", objectTypes[9]}, {"适配器序号", integer, optional}, {"显示模式", any, recordArgument}});
    c.command(1123, "平台设备_检测设备类型", "e_scene_check_device", boolean,
              {{"实例", objectTypes[9]},
               {"适配器序号", integer, optional},
               {"设备类型", integer},
               {"显示格式", integer},
               {"后台缓冲格式", integer},
               {"窗口模式", boolean}});
    c.command(1124, "平台设备_检测设备页面格式", "e_scene_check_format", boolean,
              {{"实例", objectTypes[9]},
               {"适配器序号", integer, optional},
               {"设备类型", integer},
               {"显示格式", integer},
               {"用途", integer},
               {"资源类型", integer},
               {"检测格式", integer}});
    c.command(1127, "平台顶点着色器_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[21]}, {"设备", objectTypes[9]}});
    c.command(1130, "平台状态块_应用状态块", "e_scene_apply_state", boolean, {{"实例", objectTypes[32]}});
    c.command(1131, "平台状态块_捕获设备状态", "e_scene_capture_state", boolean,
              {{"实例", objectTypes[32]}});
    c.command(1132, "平台状态块_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[32]}, {"设备", objectTypes[9]}});
    c.command(1135, "平台交换链_取后台缓冲页面", "e_scene_chain_back", boolean,
              {{"实例", objectTypes[33]}, {"后台缓冲序号", integer}, {"后台缓冲页面", objectTypes[8]}});
    c.command(1136, "平台交换链_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[33]}, {"设备", objectTypes[9]}});
    c.command(1137, "平台交换链_取显示模式", "e_scene_chain_mode", boolean,
              {{"实例", objectTypes[33]}, {"显示模式", any, recordArgument}});
    c.command(1138, "平台交换链_复制前台缓冲页面", "e_scene_chain_front", boolean,
              {{"实例", objectTypes[33]}, {"目标页面", objectTypes[8]}});
    c.command(1139, "平台交换链_取设备参数", "e_scene_chain_parameters", boolean,
              {{"实例", objectTypes[33]}, {"设备参数", any, recordArgument}});
    c.command(1140, "平台交换链_交换页面", "e_scene_chain_present", boolean,
              {{"实例", objectTypes[33]},
               {"源矩形", any, recordArgument | optional},
               {"目的矩形", any, recordArgument | optional},
               {"目标窗口", integer, optional}});
    c.command(1143, "平台像素着色器_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[39]}, {"设备", objectTypes[9]}});
    c.command(1145, "平台场景_校验立方体纹理", "e_scene_check_cube", boolean,
              {{"设备", objectTypes[9]},
               {"尺寸", integer, ref},
               {"渐进映射级数", integer, ref},
               {"用途", integer},
               {"像素格式", integer, ref},
               {"内存池类型", integer}});
    c.command(1146, "平台场景_校验纹理", "e_scene_check_texture", boolean,
              {{"设备", objectTypes[9]},
               {"宽度", integer, ref},
               {"高度", integer, ref},
               {"渐进映射级数", integer, ref},
               {"用途", integer},
               {"像素格式", integer, ref},
               {"内存池类型", integer}});
    c.command(1147, "平台场景_校验立方纹理", "e_scene_check_volume", boolean,
              {{"设备", objectTypes[9]},
               {"宽度", integer, ref},
               {"高度", integer, ref},
               {"深度", integer, ref},
               {"渐进映射级数", integer, ref},
               {"用途", integer},
               {"像素格式", integer, ref},
               {"内存池类型", integer}});
    c.command(1148, "平台场景_生成法线贴图", "e_scene_normal_map", boolean,
              {{"目标纹理", objectTypes[15]},
               {"源纹理", objectTypes[15]},
               {"源调色板单元", any, recordArgument},
               {"标志", integer},
               {"通道", integer},
               {"Amplitude", single}});
    c.command(1149, "平台场景_创建空立方体纹理", "e_scene_new_cube", boolean,
              {{"设备", objectTypes[9]},
               {"尺寸", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"立方体纹理", objectTypes[18]}});
    c.command(1153, "平台场景_从内存文件创建立方体纹理扩展", "e_scene_decode_cube", boolean,
              {{"设备", objectTypes[9]},
               {"源数据", binary},
               {"尺寸", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"纹理过滤器", integer},
               {"渐进过滤器", integer},
               {"关键色", integer},
               {"源图像文件信息", any, recordArgument},
               {"调色板", any, recordArgument},
               {"立方体纹理", objectTypes[18]}});
    c.command(1154, "平台场景_创建空纹理", "e_scene_new_texture", boolean,
              {{"设备", objectTypes[9]},
               {"宽度", integer},
               {"高度", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"纹理", objectTypes[15]}});
    c.command(1158, "平台场景_从内存文件创建纹理扩展", "e_scene_decode_texture", boolean,
              {{"设备", objectTypes[9]},
               {"源数据", binary},
               {"宽度", integer},
               {"高度", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"纹理过滤器", integer},
               {"渐进过滤器", integer},
               {"关键色", integer},
               {"源图像文件信息", any, recordArgument},
               {"调色板", any, recordArgument},
               {"纹理", objectTypes[15]}});
    c.command(1159, "平台场景_创建空立体纹理", "e_scene_new_volume", boolean,
              {{"设备", objectTypes[9]},
               {"宽度", integer},
               {"高度", integer},
               {"深度", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"立体纹理", objectTypes[17]}});
    c.command(1163, "平台场景_从内存文件创建立体纹理扩展", "e_scene_decode_volume", boolean,
              {{"设备", objectTypes[9]},
               {"源数据", binary},
               {"宽度", integer},
               {"高度", integer},
               {"深度", integer},
               {"渐进级数", integer},
               {"用途", integer},
               {"像素格式", integer},
               {"内存池类型", integer},
               {"纹理过滤器", integer},
               {"渐进过滤器", integer},
               {"关键色", integer},
               {"源图像文件信息", any, recordArgument},
               {"调色板", any, recordArgument},
               {"立体纹理", objectTypes[17]}});
    c.command(1172, "平台场景_从资源中取图像", "e_scene_image_info", boolean,
              {{"图片资源", binary}, {"图像信息", any, recordArgument}});
    c.command(1175, "平台场景_从内存中加载页面", "e_scene_decode_surface", boolean,
              {{"页面", objectTypes[8]},
               {"调色板", any, recordArgument},
               {"目标区域", any, recordArgument},
               {"图片资源", binary},
               {"原区域", any, recordArgument},
               {"过滤", integer},
               {"关键色", integer},
               {"图像信息", any, recordArgument}});
    c.command(1184, "平台场景_保存页面", "e_scene_save_surface", boolean,
              {{"目标文件", string},
               {"文件格式", integer},
               {"页面", objectTypes[8]},
               {"区域", any, recordArgument}});
    c.command(1185, "平台场景_保存纹理", "e_scene_save_texture", boolean,
              {{"目标文件", string}, {"文件格式", integer}, {"纹理", objectTypes[16]}});
    c.command(1186, "平台场景_保存立体", "e_scene_save_volume", 0,
              {{"目标文件", string},
               {"文件格式", integer},
               {"立体", objectTypes[37]},
               {"立体区域", any, recordArgument}});
    c.command(1236, "平台场景_清空模型", "e_scene_clean", boolean,
              {{"模型", objectTypes[26]},
               {"输入邻接信息", integer, 32},
               {"清空后的模型", objectTypes[26]},
               {"输出邻接信息", integer, 32}});
    c.command(1239, "平台场景_计算顶点的法向量", "e_scene_normals", boolean,
              {{"模型", objectTypes[26]}, {"邻接信息", integer, 32 | optional}});
    c.command(1240, "平台场景_计算正切向量", "e_scene_tangent", boolean,
              {{"模型", objectTypes[26]},
               {"纹理阶段索引", integer},
               {"正切数据索引", integer},
               {"副法线索引", integer},
               {"环绕标志", integer},
               {"邻接信息", integer, 32}});
    c.command(1241, "平台场景_模型子集到单一三角形带", "e_scene_single_strip", boolean,
              {{"模型", objectTypes[26]},
               {"属性标识", integer},
               {"索引缓冲创建选项", integer},
               {"索引缓冲", objectTypes[24]},
               {"顶点个数", integer, ref}});
    c.command(1242, "平台场景_模型子集到连续带", "e_scene_strips", boolean,
              {{"模型", objectTypes[26]},
               {"属性标识", integer},
               {"索引缓冲创建选项", integer},
               {"索引缓冲", objectTypes[24]},
               {"顶点个数", integer, ref},
               {"每个带三角形数量", integer, 32},
               {"带数量", integer, ref}});
    c.command(1243, "平台场景_创建模型", "e_scene_mesh_decl", boolean,
              {{"三角形数量", integer},
               {"顶点数量", integer},
               {"创建标志", integer},
               {"顶点成员数组", any, recordArgument | 32},
               {"设备", objectTypes[9]},
               {"模型", objectTypes[26]}});
    c.command(1244, "平台场景_使用灵活顶点格式创建模型", "e_scene_mesh", boolean,
              {{"三角形数量", integer},
               {"顶点数量", integer},
               {"创建标志", integer},
               {"灵活顶点格式", integer},
               {"设备", objectTypes[9]},
               {"模型", objectTypes[26]}});
    c.command(1245, "平台场景_是否相交", "e_scene_hit", boolean,
              {{"模型", objectTypes[26]},
               {"射线发出点", objectTypes[2]},
               {"射线方向", objectTypes[2]},
               {"三角形索引", integer, ref},
               {"重心坐标U分量", single, ref | optional},
               {"重心坐标V分量", single, ref | optional},
               {"距离", single, ref | optional},
               {"所有相交信息", any, recordArgument | 32 | optional}});
    c.command(1246, "平台场景_从文件中载入模型", "e_scene_load_mesh", boolean,
              {{"模型文件", string},
               {"创建标志", integer},
               {"设备", objectTypes[9]},
               {"邻接信息", integer, 32 | optional},
               {"材质数据", any, recordArgument | 32 | optional},
               {"纹理文件名", string, 32 | optional},
               {"模型", objectTypes[26]}});
    c.command(1249, "平台场景_保存模型", "e_scene_save_mesh", boolean,
              {{"模型文件", string},
               {"模型", objectTypes[26]},
               {"邻接信息", integer, 32 | optional},
               {"材质数据", any, recordArgument | 32},
               {"材质数量", integer},
               {"格式", integer, optional},
               {"纹理文件数组", string, 32}});
    c.command(1256, "平台模型_克隆模型", "e_scene_clone_decl", boolean,
              {{"实例", objectTypes[26]},
               {"选项", integer},
               {"定义", any, recordArgument | 32},
               {"设备", objectTypes[9]},
               {"输出模型", objectTypes[26]}});
    c.command(1257, "平台模型_灵活顶点克隆模型", "e_scene_clone", boolean,
              {{"实例", objectTypes[26]},
               {"选项", integer},
               {"灵活顶点", integer},
               {"设备", objectTypes[9]},
               {"输出模型", objectTypes[26]}});
    c.command(1260, "平台模型_画子模型", "e_scene_subset", boolean,
              {{"实例", objectTypes[26]}, {"标识符", integer}});
    c.command(1263, "平台模型_取顶点定义", "e_scene_decl_parts", boolean,
              {{"实例", objectTypes[26]}, {"顶点定义", any, recordArgument | 32}});
    c.command(1264, "平台模型_取设备", "e_scene_get_device", boolean,
              {{"实例", objectTypes[26]}, {"设备", objectTypes[9]}});
    c.command(1265, "平台模型_取灵活顶点", "e_scene_mesh_fvf", integer, {{"实例", objectTypes[26]}});
    c.command(1266, "平台模型_取索引缓冲", "e_scene_mesh_indices", boolean,
              {{"实例", objectTypes[26]}, {"索引缓冲", objectTypes[24]}});
    c.command(1267, "平台模型_取每顶点字节数", "e_scene_mesh_stride", integer, {{"实例", objectTypes[26]}});
    c.command(1268, "平台模型_取面数", "e_scene_mesh_faces", integer, {{"实例", objectTypes[26]}});
    c.command(1269, "平台模型_取顶点数", "e_scene_mesh_count", integer, {{"实例", objectTypes[26]}});
    c.command(1270, "平台模型_取选顶", "e_scene_mesh_flags", integer, {{"实例", objectTypes[26]}});
    c.command(1271, "平台模型_取顶点缓冲", "e_scene_mesh_vertices", boolean,
              {{"实例", objectTypes[26]}, {"顶点缓冲", objectTypes[19]}});
    c.command(1272, "平台模型_写入属性数据", "e_scene_write_attributes", boolean,
              {{"实例", objectTypes[26]}, {"数据", binary}});
    c.command(1273, "平台模型_读属性数据", "e_scene_read_attributes", boolean,
              {{"实例", objectTypes[26]}, {"大小", integer, optional}, {"数据", binary, ref}});
    c.command(1274, "平台模型_写入顶点数据", "e_scene_write_vertices", boolean,
              {{"实例", objectTypes[26]}, {"数据", binary}});
    c.command(1275, "平台模型_读顶点数据", "e_scene_read_vertices", boolean,
              {{"实例", objectTypes[26]}, {"大小", integer, optional}, {"数据", binary, ref}});
    c.command(1276, "平台模型_写入索引数据", "e_scene_write_indices", boolean,
              {{"实例", objectTypes[26]}, {"数据", binary}});
    c.command(1277, "平台模型_读索引数据", "e_scene_read_indices", boolean,
              {{"实例", objectTypes[26]}, {"大小", integer, optional}, {"数据", binary, ref}});
}
} // namespace e::catalog
