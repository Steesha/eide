#include "port_test.hpp"
#include <QUuid>

namespace e::test {
void mysqlTests() {
    const auto lib = nativeLibrary("mysql");
    require(!lib.sourceProject.isEmpty() && lib.nativeSymbols.size() == 42 &&
                lib.implementations.size() == 42 && lib.nativeRecords == QSet<int>{1, 2} &&
                lib.recordDefinitions.size() == 2 && lib.constantValues.size() == 57,
            "MySQL 记录声明、常量和方法实现");
    const Str file = "installed/e/lib/mysql.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.props == sdk.props && lib.propTypes == sdk.propTypes &&
                    lib.memberEnglish == sdk.memberEnglish,
                "MySQL 两个字段记录及类型别名");
        require(lib.commands == sdk.commands && lib.constants == sdk.constants &&
                    lib.constantEnglish == sdk.constantEnglish,
                "MySQL 命令和常量的编号与英文名");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            require(a.result == b.result && a.args == b.args && a.defaults == b.defaults &&
                        a.english == b.english && a.variadic == b.variadic &&
                        (lib.group.value(i) == 0) == (sdk.group.value(i) == 0),
                    "MySQL 原版签名 " + Str::number(i) + " " + lib.commands.value(i));
        }
    }
    // The default suite must not open a connection, including localhost.
    expectRun("mysql", R"ecc(.局部变量 文, 文本型
.局部变量 数, 整数型
.局部变量 好, 逻辑型
.局部变量 字段, 字段信息类型, , "2"
.局部变量 更改, 表更改信息类型
调试输出 (到MYSQL文本 (真), 到MYSQL文本 (假), 取文本长度 (到MYSQL文本 (1)), 取文本长度 (到MYSQL文本 (“a”)))
调试输出 (到MYSQL文本 ([2025年6月3日2时1分4秒]), 到MYSQL文本 ([2025年6月3日2时1分4秒], #MYSQL日期型), 到MYSQL文本 ([2025年6月3日2时1分4秒], #MYSQL时间型), 到MYSQL文本 ([2025年6月3日2时1分4秒], #MYSQL年份型))
好 ＝ 取客户端版本 (文)
调试输出 (好 ＝ (取文本长度 (文) ＞ 0))
调试输出 (执行SQL语句 (0, “SELECT 1”), 取记录集 (0), 取记录集行数 (0), 取字段总数 (0), 取字段宽度 (0, 0), 取字段属性 (0, “x”), 取影响行数 (0))
调试输出 (到首行 (0), 到下一行 (0), 到指定行 (0, 1), 到尾行 (0), 读字段值 (0, 0, 文), 字段是否为空 (0, “a”))
调试输出 (序号到字段名 (0, 0, 文), 字段名到序号 (0, “a”, 数), 取错误文本 (123, 文), 取文本长度 (文) ＞ 0)
字段 [1].类型 ＝ #字段基本类型
字段 [1].字段类型 ＝ #MYSQL整型
字段 [1].字段名 ＝ “编号”
字段 [1].自增量标记 ＝ 真
字段 [2].类型 ＝ #字段附加类型
字段 [2].主键 ＝ 字段 [1].字段名
更改.字段名 ＝ 字段 [2].主键
调试输出 (字段 [1].字段类型, 字段 [1].自增量标记, 更改.字段名, 创建表 (0, “无”, 字段), 修改表 (0, “无”, 更改, 字段 [1], #增加字段))
调试输出 (开始事务 (0), 保存事务 (0), 回滚事务 (0), 写字节集字段 (0, “t”, “b”, , {}), 查找记录 (0, “t”, “*”, “”, “”))
断开MySql (0)
释放记录集 (0)
返回 (0))ecc",
              "1 0 0 0\n2025-06-03 02:01:04 2025-06-03 02:01:04 2025\n真\n"
              "假 0 0 0 -1 -1 -1\n假 假 假 假 假 假\n假 假 真 真\n3 真 编号 假 假\n假 假 假 假 0\n");

    expectRun("mysql", R"ecc(.局部变量 数, 整数型
.局部变量 文, 文本型
数 ＝ 42
文 ＝ “保留”
调试输出 (读字段值 (0, “0”, 数), 数, 读字段值 (0, 0, 文), 文)
调试输出 (到MYSQL文本 (真, 0), 取文本长度 (到MYSQL文本 ([2025年6月3日], 0)), 取文本长度 (到MYSQL文本 (“0”)))
调试输出 (#MYSQL24位整型, #MYSQL字节集型, #MYSQL文本型, #MYSQL长整型)
返回 (0))ecc",
              "假 42 假 保留\n1 0 0\n9 25204 25403 8\n");

    // Opt in only inside the disposable MariaDB fixture. The server uses a
    // Unix socket and has networking disabled. Never reuse an existing table.
    if (qgetenv("ECC_TEST_MYSQL") != "1")
        return;
    auto unique = "ecc_native_" + QUuid::createUuid().toString(QUuid::Id128);
    auto body = Str(R"ecc(.局部变量 库, 整数型
.局部变量 集, 整数型
.局部变量 表, 文本型
.局部变量 文, 文本型
.局部变量 数, 整数型
.局部变量 值, 字节集
.局部变量 时间, 日期时间型
.局部变量 字段, 字段信息类型, , "4"
.局部变量 列, 字段信息类型
.局部变量 更改, 表更改信息类型
表 ＝ “@table@”
库 ＝ 连接MySql (“localhost”, “ecc_native_test”, “”, “ecc_native_test”, )
.如果真 (库 ＝ 0)
取错误文本 (0, 文)
调试输出 (文)
返回 (0)
.如果真结束
调试输出 (查找库 (库, “ecc_native_test”), 选择库 (库, “ecc_native_test”), 取服务器版本 (库, 文), 取文本长度 (文) ＞ 0)
调试输出 (执行SQL语句 (库, “SELECT 17 AS a, 29 AS `0`, 'bad' AS t, NULL AS z”))
集 ＝ 取记录集 (库)
调试输出 (读字段值 (集, 0, 数), 数, 读字段值 (集, “0”, 数), 数, 读字段值 (集, 0.5, 数), 读字段值 (集, 真, 数), 数)
调试输出 (读字段值 (集, “t”, 数), 数, 字段是否为空 (集, “z”), 读字段值 (集, “z”, 数), 数)
释放记录集 (集)
调试输出 (取库名列表 (库))
集 ＝ 取记录集 (库)
调试输出 (集 ＞ 0, 取记录集行数 (集) ＞ 0)
释放记录集 (集)
字段 [1].类型 ＝ #字段基本类型
字段 [1].字段名 ＝ “id”
字段 [1].字段类型 ＝ #MYSQL整型
字段 [1].自增量标记 ＝ 真
字段 [2].类型 ＝ #字段基本类型
字段 [2].字段名 ＝ “label”
字段 [2].字段类型 ＝ #MYSQL变长文本型
字段 [2].附加类型信息 ＝ #最大长度
字段 [2].附加内容 ＝ “64”
字段 [3].类型 ＝ #字段基本类型
字段 [3].字段名 ＝ “payload”
字段 [3].字段类型 ＝ #MYSQL字节集型
字段 [3].列内容为空 ＝ 真
字段 [4].类型 ＝ #字段附加类型
字段 [4].主键 ＝ “id”
字段 [4].索引 ＝ “label”
字段 [4].附加内容 ＝ “ix_label”
.如果真 (创建表 (库, 表, 字段) ＝ 假)
取错误文本 (库, 文)
调试输出 (文)
断开MySql (库)
返回 (0)
.如果真结束
调试输出 (查找表 (库, 表), 取表名列表 (库))
集 ＝ 取记录集 (库)
调试输出 (取记录集行数 (集) ＞ 0, 取记录集 (库))
释放记录集 (集)
调试输出 (删除索引 (库, 表, “ix_label”), 建立索引 (库, 表, “label”, “ix_name”))
列.类型 ＝ #字段基本类型
列.字段名 ＝ “remark”
列.字段类型 ＝ #MYSQL整型
列.列内容为空 ＝ 真
调试输出 (修改表 (库, 表, 更改, 列, #增加字段))
更改.字段名 ＝ “remark”
列.字段名 ＝ “memo”
调试输出 (修改表 (库, 表, 更改, 列, #修改字段))
更改.字段名 ＝ “memo”
调试输出 (修改表 (库, 表, 更改, 列, #删除字段))
调试输出 (开始事务 (库), 增加记录 (库, 表, “id=9,label='rollback'”), 回滚事务 (库))
调试输出 (开始事务 (库), 增加记录 (库, 表, “id=1,label='第一'”), 保存事务 (库))
调试输出 (增加记录 (库, 表, “id=2,label='second'”), 更新记录 (库, 表, “label='第二'”, “id=2”), 取影响行数 (库))
调试输出 (写字节集字段 (库, 表, “payload”, “id=1”, {0, 255, 65}), 写字节集字段 (库, 表, “payload”, “id=2”, {}))
调试输出 (执行SQL语句 (库, “SELECT id,label,payload,CAST('02:01:04' AS TIME) AS tm FROM ” ＋ 表 ＋ “ ORDER BY id”))
集 ＝ 取记录集 (库)
调试输出 (集 ＞ 0, 集 ≠ 库, 取记录集行数 (集), 取字段总数 (集), 取字段属性 (集, “id”), 取字段宽度 (集, 0) ＞ 0)
调试输出 (序号到字段名 (集, 1, 文), 文, 字段名到序号 (集, “label”, 数), 数)
调试输出 (读字段值 (集, “label”, 文), 文, 读字段值 (集, 2, 值), 值 ＝ {0, 255, 65}, 读字段值 (集, 3, 时间), 时间 ＝ [2000年1月1日2时1分4秒])
调试输出 (到下一行 (集), 读字段值 (集, 0, 数), 数, 读字段值 (集, 1, 文), 文, 字段是否为空 (集, 2), 到下一行 (集))
调试输出 (到首行 (集), 到指定行 (集, 1), 到尾行 (集), 到指定行 (集, 2))
释放记录集 (集)
调试输出 (读字段值 (集, 0, 数), 写字节集字段 (库, 表, “payload”, “id=2”, ))
集 ＝ 查找记录 (库, 表, “id,payload”, “id>0”, “id DESC”)
调试输出 (取记录集行数 (集), 字段是否为空 (集, “payload”), 读字段值 (集, 1, 值), 取字节集长度 (值))
释放记录集 (集)
调试输出 (执行SQL语句 (库, “SELECT missing_field FROM ” ＋ 表), 取错误文本 (库, 文), 取文本长度 (文) ＞ 0)
调试输出 (删除记录 (库, 表, “id=2”), 取影响行数 (库), 删除表 (库, 表), 查找表 (库, 表))
断开MySql (库)
调试输出 (取影响行数 (库))
返回 (0))ecc")
                    .replace("@table@", unique);
    expectRun("mysql", body,
              "真 真 真 真\n真\n真 17 真 29 假 假 29\n假 29 真 真 0\n"
              "真\n真 真\n真 真\n真 0\n真 真\n真\n真\n真\n真 真 真\n真 真 真\n真 真 1\n"
              "真 真\n真\n真 真 2 4 3 真\n真 label 真 1\n真 第一 真 真 真 真\n真 真 2 真 第二 假 假\n"
              "真 真 真 假\n假 真\n2 真 真 0\n假 真 真\n真 1 真 假\n-1\n");
}
} // namespace e::test
