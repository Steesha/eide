#include "catalog.hpp"

namespace e::catalog {
void addDataSource(Catalog &c);
void addEndpoints(Catalog &c);
void addVariants(Catalog &c);
// This table supplies ABI bindings only. The complete krnln SDK catalog
// remains authoritative for names, argument help and .e command ordinals.
Library wedbLibrary() {
    Catalog c("krnln", "d09f2340818511d396f6aaf844c7e325", "系统核心支持库", 5, 7, 688);
    constexpr Id fieldInfo = 34, any = 0x80000000, statement = 0x80000008, number = 0x80000601;
    for (int n = 1; n < int(fieldInfo); ++n)
        c.types << Str{};
    c.types << "字段信息";
    c.nativeRecords.insert(fieldInfo);
    c.props[fieldInfo] = QStringList{"名称", "类型", "最大文本长度"};
    c.propTypes[fieldInfo] = QStringList{"文本型", "整数型", "整数型"};
    auto command = [&](int op, const char *name, const char *symbol, Id type = boolean,
                       std::initializer_list<Parameter> args = {}, bool variadic = false) {
        c.command(op, name, symbol, type, args);
        if (variadic) {
            c.signatures[op].variadic = true;
            c.signatures[op].abi->flags |= 32;
        }
    };
    Parameter name{"数据库文件名", string}, db{"数据库别名或名称", string, optional},
        selector{"字段名称或位置", any, tagged}, value{"欲写入数据", any, tagged | optional},
        fields{"字段范围", string, tagged | optional | 64},
        condition{"记录条件", statement, optional | scanFilter},
        range{"记录范围", statement, optional | scanFilter}, label{"记录的标签值", integer},
        expression{"计算表达式", statement, scanValue};
    command(336, "是否支持多用户", "e_wedb_multi");
    command(337, "取错误码", "e_wedb_code", integer);
    command(338, "取错误信息", "e_wedb_error", string);
    command(339, "创建", "e_wedb_create", boolean,
            {{"欲创建数据库的文件名", string}, {"字段信息表", fieldInfo, 32}});
    for (int op : {340, 341})
        command(op, op == 340 ? "打开" : "替换打开", op == 340 ? "e_wedb_open" : "e_wedb_reopen", boolean,
                {name,
                 {"在程序中使用的别名", string, optional},
                 {"是否只读", boolean, optional},
                 {"共享方式", integer, optional, 1},
                 {"保留参数1", string, optional},
                 {"数据库密码", string, optional},
                 {"索引文件表", string, tagged | optional | 64}},
                true);
    command(342, "置当前库", "e_wedb_select", boolean, {{"数据库别名或名称", string}});
    command(343, "取当前库", "e_wedb_current", string);
    command(344, "关闭", "e_wedb_close", 0, {db});
    command(345, "全部关闭", "e_wedb_close_all", 0);
    command(346, "取库文件名", "e_wedb_path", string);
    command(347, "是否已打开", "e_wedb_used", boolean, {{"欲测试的数据库文件名", string}});
    command(348, "取记录数", "e_wedb_size", integer);
    command(349, "取创建时间", "e_wedb_created", date);
    command(350, "取字段数", "e_wedb_fields", integer);
    command(351, "取字段名", "e_wedb_field_name", string, {selector});
    command(352, "改字段名", "e_wedb_rename", boolean, {selector, {"字段的新名称", string}});
    command(353, "取字段类型", "e_wedb_field_type", integer, {selector});
    command(354, "取字段尺寸", "e_wedb_field_size", integer, {selector});
    command(355, "新建索引", "e_wedb_create_index", boolean,
            {{"欲创建索引文件的名称", string},
             {"索引类型", integer, optional, 1},
             {"索引选项", integer, optional},
             {"索引块尺寸", integer, optional, 1},
             {"被索引字段的名称", string, tagged | 64}},
            true);
    command(356, "置当前索引", "e_wedb_select_index", boolean, {{"索引名称", string}});
    command(357, "取当前索引", "e_wedb_current_index", string);
    command(358, "更新索引", "e_wedb_reindex");
    command(359, "取索引数", "e_wedb_index_count", integer);
    command(360, "取索引名", "e_wedb_index_name", string, {{"索引位置", integer}});
    command(361, "取索引字段", "e_wedb_index_fields", string, {{"索引位置", integer}});
    c.signatures[361].abi->flags |= 64;
    c.signatures[361].result += "[]";
    command(362, "置加锁重试时间", "e_wedb_timeout", 0, {{"加锁重试时间", integer, optional}});
    command(363, "锁住数据库", "e_wedb_lock_table");
    command(364, "解锁数据库", "e_wedb_unlock_table");
    command(365, "锁住增删", "e_wedb_lock_count");
    command(366, "解增删锁", "e_wedb_unlock_count");
    command(367, "锁住记录", "e_wedb_lock_rows", boolean, {{"记录号", integer, tagged | 64}}, true);
    command(368, "解锁记录", "e_wedb_unlock_rows", boolean, {{"记录号", integer, tagged | 64}}, true);
    command(369, "全部解锁", "e_wedb_unlock_all");
    command(370, "取平均值", "e_wedb_avg", number, {expression, condition});
    command(371, "求和", "e_wedb_sum", number, {expression, condition});
    command(372, "取最大值", "e_wedb_max", number, {expression, condition});
    command(373, "取最小值", "e_wedb_min", number, {expression, condition});
    command(374, "取最大时间", "e_wedb_max_time", date, {expression, condition});
    command(375, "取最小时间", "e_wedb_min_time", date, {expression, condition});
    command(376, "计算数目", "e_wedb_count", integer, {condition});
    command(377, "复制结构", "e_wedb_copy_schema", boolean, {name, fields}, true);
    command(378, "复制记录", "e_wedb_copy_rows", boolean, {name, condition, fields}, true);
    command(
        379, "计算排序", "e_wedb_csort", boolean,
        {name, {"排序表达式", statement, scanValue}, {"排序方向", boolean, optional, 1}, condition, fields},
        true);
    command(380, "排序", "e_wedb_sort", boolean,
            {name,
             {"排序字段", string, tagged | 64},
             {"排序方向", boolean, optional | tagged | 64, 1},
             condition,
             fields},
            true);
    command(
        381, "分类计算", "e_wedb_total_fields", boolean,
        {name, {"分类字段", string, tagged | 64}, {"计算方法", integer, optional, 2}, condition, fields},
        true);
    command(382, "添加", "e_wedb_add", boolean, {{"数据库别名或名称", string}, condition, fields}, true);
    command(383, "加记录", "e_wedb_append", boolean, {{"记录数据", any, tagged | optional | 64}}, true);
    command(384, "加空记录", "e_wedb_blank");
    command(385, "替换", "e_wedb_replace", boolean,
            {{"替换范围", statement, optional | scanFilter}, {"字段名称或替换数据", any, tagged | 64}},
            true);
    command(386, "修改", "e_wedb_modify", boolean, {{"修改数据", any, tagged | optional | 64}}, true);
    command(387, "删除", "e_wedb_delete", boolean, {range});
    command(388, "是否已删除", "e_wedb_deleted");
    command(389, "恢复删除", "e_wedb_recall", boolean, {range});
    command(390, "彻底删除", "e_wedb_pack");
    command(391, "清空", "e_wedb_clear");
    command(392, "读", "e_wedb_read", any, {selector});
    command(393, "写", "e_wedb_write", boolean, {selector, value});
    command(394, "读字段", "e_wedb_read_field", any, {selector, db});
    command(395, "写字段", "e_wedb_write_field", boolean, {selector, db, value});
    command(396, "附加字节集", "e_wedb_append_bytes", boolean,
            {selector, {"欲添加的字节集数据", binary, tagged | 64}}, true);
    command(397, "附加备注", "e_wedb_append_text", boolean,
            {selector, {"欲添加的文本数据", string, tagged}}, true);
    command(398, "索引查找", "e_wedb_index_seek", boolean, {{"欲搜寻值", any, tagged}}, true);
    command(399, "查找", "e_wedb_locate", boolean, {{"查找条件", statement, scanFilter}});
    command(400, "到首记录", "e_wedb_first", 0);
    command(401, "到尾记录", "e_wedb_last");
    command(402, "跳过", "e_wedb_skip", boolean, {{"欲跳过的记录数", integer, optional, 1}});
    command(403, "取记录号", "e_wedb_record", integer);
    command(404, "跳到", "e_wedb_goto", boolean, {{"欲跳到的记录号", integer}});
    command(405, "取标签", "e_wedb_label", integer);
    command(406, "记录是否存在", "e_wedb_exists", boolean, {label});
    command(407, "标签跳转", "e_wedb_bookmark", boolean, {label});
    command(408, "首记录前", "e_wedb_bof");
    command(409, "尾记录后", "e_wedb_eof");
    command(410, "写出缓存", "e_wedb_flush", 0);
    command(411, "写出所有缓存", "e_wedb_flush_all", 0);
    command(412, "编辑", "e_wedb_edit", 0,
            {{"标题", string, optional}, {"编辑方式", integer, optional}, fields}, true);
    // "语句" is the original SDK type. recordScan evaluates these expressions
    // once per row and supplies one scan object to the runtime.
    for (int op : {370, 371, 372, 373})
        c.help[op] = "记录条件按每条记录求逻辑值。仅对满足条件的记录求计算表达式的数值。";
    for (int op : {374, 375})
        c.help[op] = "记录条件按每条记录求逻辑值。计算表达式应返回日期时间型。";
    for (int op : {376, 378, 380, 382})
        c.help[op] = "记录条件按每条记录求逻辑值。省略条件时处理全部记录。";
    c.help[379] = "记录条件按每条记录求逻辑值。排序表达式应返回数值，默认按升序排列。";
    c.help[381] = "分类字段可指定字段名或文本数组。记录条件按每条记录求逻辑值。"
                  "与原版一致，求和或求平均值时，参与输出的数值分类字段按累计和与下一条记录比较。";
    for (int op : {385, 387, 389})
        c.help[op] = "范围表达式按每条记录求逻辑值。省略范围时只处理当前记录。";
    c.help[399] = "从当前记录开始逐条求查找条件的逻辑值，在首条符合条件的记录处停止。";
    for (int op : {339, 377, 378, 379, 380, 381})
        c.help[op] += "请选择尚不存在的目标文件，已有文件不会被覆盖。";
    addDataSource(c);
    addEndpoints(c);
    addVariants(c);
    return c;
}
} // namespace e::catalog
