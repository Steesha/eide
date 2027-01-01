#include "catalog.hpp"

namespace e::catalog {
void addSqlitePlatform(Catalog &c) {
    const auto db = c.object("平台Sqlite数据库", "e_sqlite_db_new");
    const auto table = c.object("平台Sqlite表", "e_sqlite_table_new");
    const auto dataset = c.object("平台Sqlite记录集", "e_sqlite_dataset_new");
    constexpr Id any = 0x80000000, longType = 0x80000401;
    Parameter d{"实例", db}, t{"实例", table}, s{"实例", dataset};
    Parameter field{"字段名称或位置", any, boxed}, out{"字段值", any, boxed | ref};
    Parameter name{"表名称", string}, transaction{"事务名称", string}, head{"是否包含表头", boolean};
    auto array = [&](int index, const char *name, const char *symbol,
                     std::initializer_list<Parameter> args) {
        c.command(index, name, symbol, string, args);
        c.signatures[index].abi->flags |= 64;
        c.signatures[index].result += "[]";
    };
    c.command(1920, "平台Sqlite引用名称", "e_sqlite_quote", string, {{"名称", string}});
    c.command(1921, "平台Sqlite数据库是否已打开", "e_sqlite_db_opened", boolean, {d});
    c.command(1922, "平台Sqlite数据库打开", "e_sqlite_db_open", boolean,
              {d, {"数据库文件", string}, {"是否允许创建", boolean}});
    c.command(1923, "平台Sqlite数据库关闭", "e_sqlite_db_close", boolean, {d});
    c.command(1924, "平台Sqlite数据库执行SQL语句", "e_sqlite_exec", boolean,
              {d, {"欲执行的SQL语句", string}});
    c.command(1925, "平台Sqlite数据库取记录集", "e_sqlite_query", dataset, {d, {"SQL语句", string}});
    c.command(1926, "平台Sqlite数据库置最大等待时间", "e_sqlite_timeout", boolean,
              {d, {"最大等待秒数", integer}});
    c.command(1927, "平台Sqlite数据库取错误码", "e_sqlite_error_code", integer, {d});
    c.command(1928, "平台Sqlite数据库取错误文本", "e_sqlite_error_text", string, {d});
    c.command(1929, "平台Sqlite数据库取最新插入ID", "e_sqlite_last_id", longType, {d});
    c.command(1930, "平台Sqlite数据库开始事务", "e_sqlite_begin", boolean, {d, transaction});
    c.command(1931, "平台Sqlite数据库提交事务", "e_sqlite_commit", boolean, {d, transaction});
    c.command(1932, "平台Sqlite数据库回滚事务", "e_sqlite_rollback", boolean, {d, transaction});
    c.command(1933, "平台Sqlite数据库表是否存在", "e_sqlite_exists", boolean, {d, {"表名", string}});
    array(1934, "平台Sqlite数据库取所有表", "e_sqlite_tables",
          {d, {"是否包含表", boolean}, {"是否包含视图", boolean}, {"是否包含临时表或视图", boolean}});
    array(1935, "平台Sqlite数据库取表内容", "e_sqlite_contents", {d, name, head});
    c.command(1936, "平台Sqlite数据库取表定义", "e_sqlite_schema", string, {d, name});
    c.command(1937, "平台Sqlite数据库读字段值", "e_sqlite_db_read", boolean,
              {d, name, field, {"查询条件", string}, out});
    c.command(1938, "平台Sqlite执行建表", "e_sqlite_create", boolean, {d, name, {"字段定义", string}});
    c.command(1939, "平台Sqlite数据库删除表", "e_sqlite_drop", boolean, {d, {"要删除的表名", string}});
    c.command(1940, "平台Sqlite数据库清空表", "e_sqlite_clear", boolean, {d, {"要清空的表名", string}});
    c.command(1941, "平台Sqlite数据库收缩数据库", "e_sqlite_vacuum", boolean, {d});

    c.command(1942, "平台Sqlite表是否已打开", "e_sqlite_opened", boolean, {t});
    c.command(1943, "平台Sqlite表打开", "e_sqlite_table_open", boolean, {t, name, {"数据库", db}});
    c.command(1944, "平台Sqlite表关闭", "e_sqlite_table_close", boolean, {t});
    c.command(1945, "平台Sqlite表到尾记录", "e_sqlite_last", boolean, {t});
    c.command(1946, "平台Sqlite表跳过", "e_sqlite_skip", boolean, {t, {"欲跳过的记录数", integer}});
    c.command(1947, "平台Sqlite表跳到", "e_sqlite_goto", boolean, {t, {"欲跳到的记录号", integer}});
    c.command(1948, "平台Sqlite表首记录前", "e_sqlite_bof", boolean, {t});
    c.command(1949, "平台Sqlite表尾记录后", "e_sqlite_eof", boolean, {t});
    c.command(1950, "平台Sqlite表编辑", "e_sqlite_edit", boolean, {t});
    c.command(1951, "平台Sqlite表插入", "e_sqlite_insert", boolean, {t});
    c.command(1952, "平台Sqlite表删除", "e_sqlite_delete", boolean, {t});
    c.command(1953, "平台Sqlite表提交", "e_sqlite_post", boolean, {t});
    c.command(1954, "平台Sqlite表取消", "e_sqlite_cancel", boolean, {t});
    c.command(1955, "平台Sqlite表刷新", "e_sqlite_refresh", boolean, {t});
    c.command(1956, "平台Sqlite表查找", "e_sqlite_locate", boolean, {t, {"查找条件", string}});
    c.command(1957, "平台Sqlite表读字段值", "e_sqlite_read", boolean, {t, field, out});
    c.command(1958, "平台Sqlite表写字段值", "e_sqlite_write", boolean, {t, field, {"字段值", any, boxed}});
    c.command(1959, "平台Sqlite表取表名", "e_sqlite_name", string, {t});
    c.command(1960, "平台Sqlite表取记录号", "e_sqlite_position", integer, {t});
    c.command(1961, "平台Sqlite表取记录个数", "e_sqlite_count", integer, {t});
    array(1962, "平台Sqlite表取所有记录", "e_sqlite_table_contents", {t, head});
    c.command(1963, "平台Sqlite表取字段个数", "e_sqlite_field_count", integer, {t});
    array(1964, "平台Sqlite表取所有字段", "e_sqlite_fields", {t});

    c.command(1965, "平台Sqlite记录集置SQL语句", "e_sqlite_set_sql", boolean,
              {s, {"SQL语句", string}, {"数据库", db}});
    c.command(1966, "平台Sqlite记录集取参数个数", "e_sqlite_parameter_count", integer, {s});
    array(1967, "平台Sqlite记录集取所有参数", "e_sqlite_parameters", {s});
    c.command(1968, "平台Sqlite记录集绑定参数", "e_sqlite_bind", boolean,
              {s, {"参数名称或索引", any, boxed}, {"要绑定的值", any, boxed | optional}});
    c.command(1969, "平台Sqlite记录集是否已打开", "e_sqlite_opened", boolean, {s});
    c.command(1970, "平台Sqlite记录集打开", "e_sqlite_dataset_open", boolean, {s});
    c.command(1971, "平台Sqlite记录集关闭", "e_sqlite_dataset_close", boolean, {s});
    c.command(1972, "平台Sqlite记录集读字段值", "e_sqlite_read", boolean, {s, field, out});
    c.command(1973, "平台Sqlite记录集到下一记录", "e_sqlite_next", boolean, {s});
    c.command(1974, "平台Sqlite记录集首记录前", "e_sqlite_bof", boolean, {s});
    c.command(1975, "平台Sqlite记录集尾记录后", "e_sqlite_eof", boolean, {s});
    c.command(1976, "平台Sqlite记录集取记录个数", "e_sqlite_count", integer, {s});
    array(1977, "平台Sqlite记录集取所有记录", "e_sqlite_dataset_contents", {s, head});
    c.command(1978, "平台Sqlite记录集取字段个数", "e_sqlite_field_count", integer, {s});
    array(1979, "平台Sqlite记录集取所有字段", "e_sqlite_fields", {s});
}
} // namespace e::catalog
