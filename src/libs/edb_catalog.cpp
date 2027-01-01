#include "catalog.hpp"

namespace e::catalog {
void addEdbPlatform(Catalog &c) {
    const auto connection = c.object("平台数据库连接", "e_edb_connection");
    const auto records = c.object("平台记录集", "e_edb_records");
    constexpr Id any = 0x80000000;
    c.props[connection] =
        QStringList{"左边", "顶边",     "宽度",     "高度",       "标记",       "可视",
                    "禁止", "鼠标指针", "最后错误", "是否已连接", "对象提供者", "引擎版本"};
    c.propTypes[connection] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型",
                                          "逻辑型", "字节集", "文本型", "逻辑型", "文本型", "文本型"};
    c.props[records] = QStringList{"左边",     "顶边",     "宽度",     "高度",       "标记",
                                   "可视",     "禁止",     "鼠标指针", "是否已打开", "操作状态",
                                   "记录数量", "字段数量", "首记录前", "尾记录后",   "当前位置"};
    c.propTypes[records] =
        QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型", "字节集",
                    "逻辑型", "整数型", "整数型", "整数型", "逻辑型", "逻辑型", "整数型"};
    c.writableProperties[records].insert("当前位置");
    Parameter db{"连接实例", connection}, rows{"记录集实例", records}, field{"序号或字段名", any, boxed};
    c.command(2000, "平台建立数据库连接", "e_edb_connect", boolean, {db, {"连接文本", string}});
    c.command(2001, "平台连接Access", "e_edb_access", boolean, {db, {"文件名", string}, {"密码", string}});
    c.command(2002, "平台连接SQLServer", "e_edb_sqlserver", boolean,
              {db, {"服务器名", string}, {"数据库名", string}, {"用户名", string}, {"密码", string}});
    c.command(2003, "平台连接持久文件", "e_edb_persist", boolean, {db});
    c.command(2004, "平台数据库关闭", "e_edb_close", boolean, {db});
    c.command(2005, "平台数据库执行SQL", "e_edb_exec", boolean,
              {db, {"SQL语句", string}, {"超时时间", integer}});
    c.command(2006, "平台数据库取得权限", "e_edb_mode", integer, {db});
    c.command(2007, "平台数据库设置权限", "e_edb_set_mode", boolean, {db, {"要设置的模式", integer}});
    c.command(2008, "平台数据库置连接超时", "e_edb_set_login_timeout", boolean,
              {db, {"超时时间", integer}});
    c.command(2009, "平台数据库取连接超时", "e_edb_login_timeout", integer, {db});
    c.command(2010, "平台数据库置命令超时", "e_edb_set_timeout", boolean, {db, {"超时时间", integer}});
    c.command(2011, "平台数据库取命令超时", "e_edb_timeout", integer, {db});
    c.command(2012, "平台数据库开始事务", "e_edb_begin", integer, {db});
    c.command(2013, "平台数据库保存事务", "e_edb_commit", boolean, {db});
    c.command(2014, "平台数据库回滚事务", "e_edb_rollback", boolean, {db});
    c.command(2015, "平台记录集置连接", "e_edb_attach", boolean, {rows, {"连接", connection}});
    c.command(2016, "平台记录集取连接", "e_edb_get_connection", connection, {rows});
    c.command(2017, "平台记录集打开", "e_edb_open", boolean,
              {rows, {"命令文本", string}, {"命令类型", integer}, {"游标类型", integer}});
    c.command(2018, "平台记录集打开并排序", "e_edb_sort", boolean,
              {rows, {"表名", string}, {"排序条件", string}});
    c.command(2019, "平台记录集打开并过滤", "e_edb_open_filter", boolean,
              {rows, {"表名", string}, {"过滤条件", string}});
    c.command(2020, "平台记录集关闭", "e_edb_records_close", 0, {rows});
    c.command(2021, "平台记录集添加", "e_edb_add", boolean, {rows});
    c.command(2022, "平台记录集更新", "e_edb_update", boolean, {rows});
    c.command(2023, "平台记录集删除", "e_edb_delete", boolean, {rows, {"删除选项", integer}});
    c.command(2024, "平台记录集写字段", "e_edb_write", boolean,
              {rows, field, {"值", any, boxed}, {"日期时间类型", integer}});
    c.command(2025, "平台记录集读字段", "e_edb_read", boolean, {rows, field, {"值", any, boxed | ref}});
    c.command(2026, "平台记录集保存到XML", "e_edb_save_xml", boolean, {rows, {"XML文件名", string}});
    c.command(2027, "平台记录集保存到ADTG", "e_edb_save_adtg", boolean, {rows, {"ADTG文件名", string}});
    c.command(2028, "平台记录集移到", "e_edb_move", boolean,
              {rows, {"目标记录号", integer}, {"相对移动", boolean}});
    c.command(2029, "平台记录集取字段名", "e_edb_field_name", string, {rows, {"字段序号", integer}});
    c.command(2030, "平台记录集取字段属性", "e_edb_field_attrs", integer, {rows, field});
    c.command(2031, "平台记录集取字段定义长度", "e_edb_field_length", integer, {rows, field});
    c.command(2032, "平台记录集取字段实际长度", "e_edb_field_size", integer, {rows, field});
    c.command(2033, "平台记录集取字段类型", "e_edb_field_type", integer, {rows, field});
    c.command(2034, "平台记录集字段是否为空", "e_edb_is_null", boolean, {rows, field});
    c.command(2035, "平台记录集查找", "e_edb_find", boolean,
              {rows, {"查找条件", string}, {"查找方向", integer}});
    c.command(2036, "平台记录集查找下一个", "e_edb_find_next", boolean, {rows});
    c.command(2037, "平台记录集过滤记录", "e_edb_filter", boolean, {rows, {"过滤条件", string}});
}
} // namespace e::catalog
