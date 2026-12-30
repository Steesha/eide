#include "port_test.hpp"
#include "libs/catalog.hpp"
#include "dependencies.hpp"

namespace e::test {
void variantsTests() {
    const auto api=catalog::wedbLibrary();
    require(api.nativeTypes.contains(49) && api.members.value(49).size()==14 && api.unavailableTypes.contains(48) &&
            api.unavailableCommands.contains(616) && !api.nativeSymbols.contains(616) &&
            api.enums.value(50).value("变体型数组")==13,"变体型原生接口和枚举");
    const Str sdkFile="installed/e/lib/krnln.fne";
    if(QFileInfo::exists(sdkFile)) {
        const auto sdk=Library::fromFile(sdkFile);
        for(int id:api.members.value(49)) {
            const auto a=api.signatures.value(id),b=sdk.signatures.value(id);
            require(api.commands.value(id)==sdk.commands.value(id) && api.group.value(id)==sdk.group.value(id) &&
                    a.result==b.result && a.args==b.args && a.english==b.english &&
                    a.defaults==b.defaults && (id==616 || api.nativeSymbols.contains(id)),
                    "变体型 SDK 命令 "+Str::number(id));
        }
    }
    for(const auto &statement:{Str(".局部变量 旧对象, 对象"),Str(".局部变量 旧对象, krnln.对象"),
                               Str(".局部变量 v, 变体型\nv.取对象 ()")}) {
        auto p=Project::create("旧接口",false);
        auto file=p.paths("源码").first();
        p.files[file]=(".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n"+statement+"\n返回 (0)\n").toUtf8();
        auto deps=Dependencies::inspect(p);
        require(deps.nativeTargets().isEmpty() && deps.problems("Windows").join("").contains("COM") &&
                deps.legacyErrors.isEmpty(),"COM 依赖只允许原格式编辑和导出 "+statement);
        if(!statement.contains("krnln.")) {
            auto raw=encodeLegacy(p,{});
            const auto restored=decodeLegacy(raw,{});
            require(encodeLegacy(restored,{})==raw &&
                    Dependencies::inspect(restored).problems(hostPlatform()).join("").contains("COM"),
                    "COM 原始类型、方法编号及说明");
        }
    }
    auto local=Project::create("同名对象",false);
    local.files[local.paths("源码").first()]=R"ecc(.版本 2
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 本地, 对象
.局部变量 对象名, 变体型
.局部变量 对象, 整数型
.禁用 对象名.取对象 ()
调试输出 (本地.取对象 (), “对象名.取对象 ()”)
返回 (0)
.类 对象
.子程序 取对象, 整数型, 公开
返回 (3)
)ecc";
    require(Dependencies::inspect(local).nativeTargets()==allPlatforms(),"本地同名类型、方法和禁用语句不依赖 COM");
    expectNative(local,"3 对象名.取对象 ()\n");
    expectRun("krnln",R"ecc(.局部变量 v, 变体型
.局部变量 w, 变体型
.局部变量 各项, 变体型, , "3"
.局部变量 文本表, 文本型, , "2"
.局部变量 数组, 整数型, , "2"
.局部变量 数据, 字节集
.局部变量 型, 变体类型
调试输出 (v.取类型 (), v.取数组成员数 (), v.取文本 (), v.取日期 ())
v.清除 ()
调试输出 (v.取类型 () ＝ #变体类型.空, v.取文本 () ＝ “”, v.取数值 (), v.取逻辑值 ())
调试输出 (v.赋值 (123), v.取文本 (3), v.取数值 (), v.取日期 (), v.取逻辑值 ())
w ＝ v
调试输出 (v.赋值 (8, 0), v.赋值 (8, 1), v.取数值 (), v.赋值 (真), w.取数值 ())
调试输出 (v.取类型 (), v.取文本 (), v.取数值 (), v.取日期 (), v.取逻辑值 ())
调试输出 (v.赋值 (“中A”), v.取类型 (), v.取字节集 () ＝ {45,78,65,0}, v.取日期 ())
调试输出 (v.赋值 (“true”), v.取逻辑值 (), v.赋值 (“真”), v.取逻辑值 ())
调试输出 (v.赋值 (“1.25”), v.取日期 (), v.取数值 (), v.取逻辑值 ())
调试输出 (v.赋值 (指定时间 (2023, 1, 2, 7, 5, 2)), v.取文本 (), v.取日期 ())
型 ＝ #变体类型.日期型
调试输出 (v.置类型 (型), v.取类型 (), v.取文本 (), v.置类型 (#变体类型.未知), v.取类型 ())
调试输出 (v.创建数组 (3, 4), v.取类型 (), v.取数组成员数 ())
调试输出 (v.赋值 (1.6, 1), v.赋值 (-1.5, 2), v.赋值 (2.5, 3), v.赋值 (3.5, 4))
调试输出 (v.取数值 (1), v.取数值 (2), v.取数值 (3), v.取数值 (4))
调试输出 (v.赋值 (1, 0), v.赋值 (1, 5), v.赋值 (“x”, 2), v.赋值 (, 2), v.取数值 (2))
w ＝ v.取变体型 ()
调试输出 (w.赋值 (“23”, 1), w.取数值 (1), v.取数值 (1))
w ＝ v.取变体型 (0)
调试输出 (w.取类型 (), w.取数组成员数 (), v.取日期 (5))
数据 ＝ {1,2,255}
调试输出 (v.赋值 (数据), v.取类型 (), v.取数组成员数 (), v.取字节集 () ＝ 数据)
调试输出 (v.赋值 (257, 2), v.赋值 (真, 1), v.取数值 (2), v.取数值 (3), v.取字节集 () ＝ {255,2,255})
调试输出 (v.赋值 ({255,128}), v.取字节集 () ＝ {255,128}, 取字节集长度 (v.取字节集 (1)))
文本表 [1] ＝ “甲”
文本表 [2] ＝ “乙”
调试输出 (v.赋值 (文本表), v.取类型 (), v.取文本 (1), v.取文本 (2))
各项 [1].赋值 (“甲”)
各项 [2].赋值 (12)
各项 [3].赋值 (真)
调试输出 (v.赋值 (各项), v.取类型 () ＝ #变体类型.变体型数组, v.取文本 (1), v.取数值 (2), v.取文本 (3))
各项 [1].清除 ()
调试输出 (w.赋值 (v), w.赋值 (“另”, 1), w.取文本 (1), v.取文本 (1))
数组 [1] ＝ 33
数组 [2] ＝ -4
w.赋值 (数组)
调试输出 (v.赋值 (w, 2), v.取类型 (), v.取数组成员数 ())
w ＝ v.取变体型 (2)
调试输出 (w.取类型 (), w.取数组成员数 (), w.取数值 (1), w.取数值 (2))
调试输出 (v.创建数组 (10, 2), v.赋值 (“A”, 1), v.赋值 (真, 2), v.取文本 (2))
调试输出 (v.创建数组 (1, 0), v.创建数组 (11, 3), v.取类型 (), v.取数组成员数 ())
调试输出 (v.创建数组 (9, 1), v.取类型 (), v.取数组成员数 ())
调试输出 (v.赋值 (), v.取类型 (), v.取数组成员数 ())
返回 (0))ecc","1 -1 0 1899年12月30日\n真 真 0 假\n真 123 123 1900年5月2日 真\n假 假 123 真 123\n"
        "3 -1 -1 1899年12月29日 真\n真 2 真 100年1月1日\n真 真 真 假\n真 1899年12月30日1时25分 1.25 真\n"
        "真 2023/1/2 7:05:02 2023年1月2日7时5分2秒\n真 4 0:00:00 假 0\n真 7 4\n真 真 真 真\n2 -2 2 4\n"
        "假 假 假 假 -2\n真 23 2\n0 -1 100年1月1日\n真 7 3 真\n假 真 2 255 真\n真 真 0\n"
        "真 8 甲 乙\n真 真 甲 12 -1\n真 真 另 甲\n真 13 3\n7 2 33 -4\n真 真 真 -1\n真 假 7 0\n假 7 0\n假 0 -1\n");
}
} // namespace e::test
