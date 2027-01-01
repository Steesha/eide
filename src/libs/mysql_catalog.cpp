#include "catalog.hpp"

namespace e::catalog {
void addMysqlPlatform(Catalog &c) {
    constexpr Id longType = 0x80000401, any = 0x80000000;
    Parameter db{"MySql句柄", integer}, rows{"记录集句柄", integer}, field{"字段", any, boxed};
    Parameter table{"表名", string}, database{"库名", string}, column{"字段名", string},
        where{"条件", string};
    Parameter index{"索引名", string}, values{"赋值语句", string}, output{"结果变量", string, ref};
    c.command(2101, "平台MySQL连接", "e_mysql_connect", integer,
              {{"MySql服务器地址", string},
               {"用户名", string},
               {"密码", string},
               {"数据库名", string},
               {"端口", integer}});
    c.command(2102, "平台MySQL断开", "e_mysql_close", 0, {db});
    c.command(2103, "平台MySQL执行SQL语句", "e_mysql_query", boolean, {db, {"Sql语句", string}});
    c.command(2104, "平台MySQL取记录集", "e_mysql_store", integer, {db});
    c.command(2105, "平台MySQL释放记录集", "e_mysql_free", 0, {rows});
    c.command(2106, "平台MySQL读字段值", "e_mysql_read", boolean,
              {rows, field, {"结果变量", any, boxed | ref}});
    c.command(2107, "平台MySQL取记录集行数", "e_mysql_count", longType, {rows});
    c.command(2110, "平台MySQL到下一行", "e_mysql_next", boolean, {rows});
    c.command(2111, "平台MySQL到指定行", "e_mysql_seek", boolean, {rows, {"记录位置", longType}});
    c.command(2114, "平台MySQL取字段总数", "e_mysql_columns", integer, {rows});
    c.command(2115, "平台MySQL序号到字段名", "e_mysql_field_name", boolean,
              {rows, {"序号", integer}, output});
    c.command(2116, "平台MySQL字段名到序号", "e_mysql_field_index", boolean,
              {rows, column, {"结果变量", integer, ref}});
    c.command(2117, "平台MySQL查找记录", "e_mysql_select", integer,
              {db, table, column, {"查找条件", string}, {"排序条件", string}});
    c.command(2118, "平台MySQL增加记录", "e_mysql_insert", boolean, {db, table, values});
    c.command(2119, "平台MySQL更新记录", "e_mysql_update", boolean, {db, table, values, where});
    c.command(2120, "平台MySQL删除记录", "e_mysql_delete", boolean, {db, table, where});
    c.command(2121, "平台MySQL取字段宽度", "e_mysql_width", integer, {rows, {"字段序号", integer}});
    c.command(2122, "平台MySQL取字段属性", "e_mysql_type", integer,
              {rows, {"字段名或字段序号", any, boxed}});
    c.command(2123, "平台MySQL取服务器版本", "e_mysql_server", boolean, {db, output});
    c.command(2124, "平台MySQL取客户端版本", "e_mysql_client", boolean, {output});
    c.command(2125, "平台MySQL创建库", "e_mysql_create_database", boolean, {db, database});
    c.command(2126, "平台MySQL删除库", "e_mysql_drop_database", boolean, {db, database});
    c.command(2127, "平台MySQL查找库", "e_mysql_find_database", boolean, {db, database});
    c.command(2128, "平台MySQL取库名列表", "e_mysql_databases", boolean, {db});
    c.command(2129, "平台MySQL创建表", "e_mysql_create_table", boolean,
              {db, table, {"字段信息表", any, recordArgument | 32}});
    c.command(2130, "平台MySQL修改表", "e_mysql_alter_table", boolean,
              {db,
               table,
               {"更改信息表", any, recordArgument},
               {"字段信息", any, recordArgument},
               {"修改类型", integer}});
    c.command(2131, "平台MySQL删除表", "e_mysql_drop_table", boolean, {db, table});
    c.command(2132, "平台MySQL查找表", "e_mysql_find_table", boolean, {db, table});
    c.command(2133, "平台MySQL取表名列表", "e_mysql_tables", boolean, {db});
    c.command(2139, "平台MySQL建立索引", "e_mysql_create_index", boolean,
              {db, table, {"列名", string}, index});
    c.command(2140, "平台MySQL删除索引", "e_mysql_drop_index", boolean, {db, table, index});
    c.command(2141, "平台MySQL取错误文本", "e_mysql_error", boolean, {db, {"错误信息", string, ref}});
    c.command(2142, "平台MySQL开始事务", "e_mysql_begin", boolean, {db});
    c.command(2143, "平台MySQL保存事务", "e_mysql_commit", boolean, {db});
    c.command(2144, "平台MySQL回滚事务", "e_mysql_rollback", boolean, {db});
    c.command(2145, "平台MySQL到文本", "e_mysql_text", string,
              {{"易语言类型数据", any, boxed}, {"时间类型", integer}});
    c.command(2146, "平台MySQL写字节集字段", "e_mysql_write_binary", boolean,
              {db, table, column, where, {"二进制数据", binary}, {"已提供数据", boolean}});
    c.command(2147, "平台MySQL字段是否为空", "e_mysql_null", boolean, {rows, field});
    c.command(2148, "平台MySQL选择库", "e_mysql_use", boolean, {db, database});
    c.command(2151, "平台MySQL取影响行数", "e_mysql_affected", longType, {db});
}
} // namespace e::catalog
