#include "port_test.hpp"

namespace e::test {
namespace {
void sqliteInterfaceTests() {
    auto base = nativeLibrary("sqlite3");
    auto compatible = nativeLibrary("SqliteDB");
    require(!base.sourceProject.isEmpty() && base.sourceProject == compatible.sourceProject &&
                base.nativeSymbols == compatible.nativeSymbols && base.nativeSymbols.size() == 83 &&
                base.name != compatible.name && base.guid != compatible.guid &&
                compatible.sourceModule == base.name,
            "两版 SQLite 应共用实现并保留各自标识");
    for (const auto &lib : {base, compatible}) {
        require(lib.nativeTypes.size() == 3 && lib.nativeRecords == QSet<int>{10} &&
                    lib.implementations.size() == 83 && lib.signatures.size() == 95 &&
                    lib.commands.size() == 230 && lib.group[47] == 0 && lib.nativeSymbols.contains(47),
                "SQLite 的对象、记录、命令空槽和隐藏的结束事务");
        const auto file = "installed/e/lib/" + lib.name + ".fne";
        if (!QFileInfo::exists(file))
            continue;
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.typeEnglish == sdk.typeEnglish && lib.types == sdk.types &&
                    lib.props.value(10) == sdk.props.value(10) &&
                    lib.propTypes.value(10) == sdk.propTypes.value(10) &&
                    lib.memberEnglish.value(10) == sdk.memberEnglish.value(10),
                lib.name + " 类型与字段");
        require(lib.commands == sdk.commands && lib.group == sdk.group && lib.members == sdk.members,
                lib.name + " 原版命令表和所属类型");
        for (auto it = lib.signatures.cbegin(); it != lib.signatures.cend(); ++it) {
            auto original = sdk.signatures.value(it.key());
            require(it->result == original.result && it->args == original.args &&
                        it->defaults == original.defaults && it->english == original.english &&
                        it->variadic == original.variadic,
                    lib.name + " 原版方法 " + Str::number(it.key()) + " " + lib.commands.value(it.key()));
        }
    }
}
} // namespace
void sqliteTests() {
    sqliteInterfaceTests();
    expectRun(
        "SqliteDB", R"ecc(.局部变量 库, Sqlite数据库
.局部变量 游标, Sqlite记录集
.局部变量 列, Sqlite字段信息
.局部变量 值, 整数型
.局部变量 成功, 逻辑型
.局部变量 空块, 字节集
.局部变量 内容, 文本型
调试输出 (库.打开 (, 真), 库.创建表 (“表”, 列), 库.取错误码 () ≠ 0)
列.名称 ＝ “a” ＋ #引号 ＋ “b”
列.类型 ＝ 99
调试输出 (库.创建表 (“表”, 列), 库.表是否存在 (“表”))
列.类型 ＝ 10
调试输出 (库.创建表 (“表”, 列), 库.表是否存在 (“表”))
调试输出 (库.执行SQL语句 (“INSERT INTO 表 VALUES ('无效整数')”))
调试输出 (库.读字段值 (“表”, 列.名称, , 内容), 内容)
值 ＝ 81
调试输出 (库.读字段值 (“表”, 列.名称, , 值), 值, 库.取错误码 () ≠ 0)
游标 ＝ 库.取记录集 (“SELECT 10 AS '2', 20 AS 二, '文字' AS 三, typeof(?), typeof(?), typeof(?), ?”)
调试输出 (游标.绑定参数 (1, ), 游标.绑定参数 (2, “”), 游标.绑定参数 (3, 空块), 游标.绑定参数 (4, 到长整数 (4294967299)))
调试输出 (游标.打开 (), 游标.到下一记录 (), 游标.读字段整数值 (“2”), 游标.读字段整数值 (2))
调试输出 (游标.读字段文本值 (4), 游标.读字段文本值 (5), 游标.读字段文本值 (6), 游标.读字段长整数值 (7))
调试输出 (游标.读字段值 (3, 值), 值, 游标.读字段整数值 (3, 成功), 成功, 游标.读字段整数值 (1, 成功), 成功)
返回 (0))ecc",
        "真 假 真\n假 假\n真 真\n真\n真 无效整数\n假 81 真\n真 真 真 真\n真 真 10 20\nnull text blob 4294967299\n假 81 0 假 10 真\n");
    expectRun("sqlite3", R"ecc(.局部变量 库, Sqlite数据库
.局部变量 查询, Sqlite记录集
.局部变量 表单, 文本型, , "0"
.局部变量 文, 文本型
.局部变量 值, 字节集
.局部变量 成功, 逻辑型
.局部变量 大数, 长整数型
调试输出 (库.是否已打开 (), 库.打开 (), 库.取错误码 () ≠ 0, 取文本长度 (库.取错误文本 ()) ＞ 0)
调试输出 (库.打开 (“”, 真), 库.是否已打开 (), 库.置最大等待时间 (1))
调试输出 (库.执行SQL语句 (“CREATE TABLE 条目(序号 INTEGER PRIMARY KEY, 名称 TEXT, 金额 REAL, 内容 BLOB, 注释); CREATE TEMP TABLE 临时(a); CREATE VIEW 视图 AS SELECT * FROM 条目”))
调试输出 (库.表是否存在 (“临时”), 库.表是否存在 (“视图”), 取数组成员数 (库.取所有表 ()), 取数组成员数 (库.取所有表 (假, 真)), 取数组成员数 (库.取所有表 (真, 真, 真)))
调试输出 (查询.置SQL语句 (“INSERT INTO 条目(名称,金额,内容,注释) VALUES ($name,?,:data,$memo)”, 库), 查询.是否已打开 (), 查询.取参数个数 ())
表单 ＝ 查询.取所有参数 ()
调试输出 (表单 [1], 表单 [2] ＝ “”, 表单 [3], 表单 [4])
调试输出 (查询.绑定参数 (“$name”, “甲'乙”), 查询.绑定参数 (2, 1.25), 查询.绑定参数 (“:data”, {0, 255, 1}), 查询.绑定参数 (4, ), 查询.绑定参数 (5, 8))
调试输出 (取数组成员数 (库.取表内容 (“条目”, 真)), 查询.打开 (), 查询.取记录个数 (), 库.取最新插入ID (), 查询.关闭 ())
调试输出 (库.读字段值 (“条目”, 2, , 文), 文, 库.读字段值 (“视图”, “内容”, “序号=1”, 值), 值 ＝ {0, 255, 1})
查询 ＝ 库.取记录集 (“SELECT 序号,名称,金额,内容,注释 IS NULL AS 缺省,4294967299 AS 长值,'2025-06-03 02:01:04' AS 日期 FROM 条目 WHERE 序号=$n OR 序号=$n”)
调试输出 (查询.是否已打开 (), 查询.取参数个数 (), 查询.绑定参数 (“$n”, 1), 查询.打开 (), 查询.是否已打开 (), 查询.取记录个数 ())
表单 ＝ 查询.取所有字段 ()
调试输出 (查询.取字段个数 (), 表单 [1], 表单 [7], 查询.首记录前 (), 查询.尾记录后 (), 查询.到下一记录 ())
调试输出 (查询.读字段整数值 (0, 成功), 成功, 查询.读字段整数值 (“序号”, 成功), 成功, 查询.读字段字节值 (1), 查询.读字段短整数值 (1))
调试输出 (查询.读字段文本值 (2), 查询.读字段小数值 (3), 查询.读字段双精度小数值 (“金额”), 查询.读字段字节集值 (4) ＝ 值, 查询.读字段逻辑值 (5))
调试输出 (查询.读字段值 (6, 大数), 大数, 查询.读字段长整数值 (6), 查询.读字段日期时间值 (7) ＝ [2025年6月3日2时1分4秒])
调试输出 (查询.到下一记录 (), 查询.尾记录后 ())
表单 ＝ 查询.取所有记录 (真)
调试输出 (取数组成员数 (表单, 1), 取数组成员数 (表单, 2), 表单 [1][2], 表单 [2][2], 查询.首记录前 ())
调试输出 (查询.绑定参数 (1, 3), 查询.打开 (), 查询.首记录前 (), 查询.尾记录后 (), 取数组成员数 (查询.取所有记录 (真)))
调试输出 (查询.关闭 (), 查询.打开 (), 库.执行SQL语句 (“INSERT INTO 不存在 VALUES(1)”), 库.取错误码 () ≠ 0, 库.清空表 (“条目”), 库.取错误码 ())
调试输出 (库.删除表 (“条目”), 库.表是否存在 (“条目”), 库.收缩数据库 (), 库.关闭 ())
返回 (0))ecc",
              "假 假 真 真\n真 真 真\n真\n真 真 1 1 3\n真 假 4\n$name 真 :data $memo\n"
              "真 真 真 真 假\n0 真 0 1 真\n真 甲'乙 真 真\n假 1 真 真 真 1\n7 序号 日期 真 假 真\n"
              "0 假 1 真 1 1\n甲'乙 1.25 1.25 真 真\n真 4294967299 4294967299 真\n假 真\n"
              "2 7 名称 甲'乙 真\n真 真 真 真 0\n真 假 假 真 真 0\n真 假 真 真\n");

    expectRun("SqliteDB", R"ecc(.局部变量 库, Sqlite数据库
.局部变量 表, Sqlite表
.局部变量 字段, Sqlite字段信息, , "3"
.局部变量 单列, Sqlite字段信息
.局部变量 文, 文本型
.局部变量 数据, 文本型, , "0"
.局部变量 i, 整数型
字段 [1].名称 ＝ “编号”
字段 [1].类型 ＝ -1
字段 [2].名称 ＝ “标题”
字段 [2].类型 ＝ 10
字段 [2].最大文本长度 ＝ 8
字段 [3].名称 ＝ “数量”
字段 [3].类型 ＝ 3
单列.名称 ＝ “值”
调试输出 (库.打开 (, 真), 库.创建表 (“单列”, 单列), 库.创建表 (“明细”, 字段), 取文本长度 (库.取表定义 (“明细”)) ＞ 0)
调试输出 (表.是否已打开 (), 表.打开 (“明细”, 库), 表.取表名 (), 表.取字段个数 (), 表.取记录个数 (), 表.首记录前 (), 表.尾记录后 ())
数据 ＝ 表.取所有字段 ()
调试输出 (数据 [1], 数据 [2], 数据 [3], 库.开始事务 (“批量”))
.计次循环首 (3, i)
    调试输出 (表.插入 (), 表.写字段值 (“标题”, “订单” ＋ 到文本 (i)), 表.写字段值 (3, i), 表.提交 (), 表.取记录号 (), 表.取记录个数 ())
.计次循环尾 ()
调试输出 (库.提交事务 (“批量”), 表.到首记录 (), 表.读字段文本值 (2), 表.跳过 (), 表.取记录号 (), 表.跳过 (-1), 表.取记录号 ())
调试输出 (表.跳到 (2), 表.编辑 (), 表.写字段值 (2, “取消”), 表.取消 (), 表.读字段文本值 (“标题”))
调试输出 (表.编辑 (), 表.写字段值 (2, “已修改”), 表.提交 (), 表.读字段值 (2, 文), 文, 表.取记录号 ())
调试输出 (表.查找 (“数量=1”), 表.取记录号 (), 表.查找 (“数量=3”), 表.取记录号 (), 表.到上一记录 (), 表.读字段整数值 (3))
调试输出 (表.到下一记录 (), 表.到下一记录 (), 表.尾记录后 (), 表.取记录号 (), 表.到尾记录 ())
调试输出 (库.开始事务 (), 表.删除 (), 表.取记录号 (), 表.取记录个数 (), 库.回滚事务 (), 表.取记录个数 ())
调试输出 (表.到首记录 (), 表.刷新 (), 表.取记录号 (), 表.读字段文本值 (2))
数据 ＝ 表.取所有记录 (真)
调试输出 (取数组成员数 (数据), 数据 [1][1], 数据 [3][2], 数据 [4][3], 表.关闭 (), 表.是否已打开 ())
调试输出 (库.执行SQL语句 (“CREATE TABLE 组合(a INTEGER,b TEXT,c,PRIMARY KEY(a,b)) WITHOUT ROWID; INSERT INTO 组合 VALUES(1,'A',1),(1,'B',2)”))
调试输出 (表.打开 (“组合”, 库), 表.到尾记录 (), 表.编辑 (), 表.写字段值 (3, 9), 表.提交 (), 表.读字段整数值 (3), 表.到首记录 (), 表.读字段整数值 (3))
调试输出 (库.关闭 (), 表.是否已打开 (), 库.打开 (, 真), 表.是否已打开 (), 库.表是否存在 (“明细”))
返回 (0))ecc",
              "真 真 真 真\n假 真 明细 3 0 真 真\n编号 标题 数量 真\n"
              "真 真 真 真 0 1\n真 真 真 真 0 2\n真 真 真 真 0 3\n真 真 订单1 真 2 真 1\n"
              "真 真 真 真 订单2\n真 真 真 真 已修改 2\n假 2 真 3 真 2\n真 假 真 4 真\n"
              "真 真 0 2 真 3\n真 真 1 订单1\n12 编号 已修改 3 真 假\n真\n真 真 真 真 真 9 真 1\n"
              "真 假 真 假 假\n");
}
} // namespace e::test
