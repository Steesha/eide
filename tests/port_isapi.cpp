#include "port_test.hpp"

namespace e::test {
void isapiTests() {
    auto lib = nativeLibrary("isapi");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 2 && lib.nativeSymbols.size() == 20 &&
                lib.unavailableCommands.size() == 39 && lib.extensionCommands.size() == 4,
            "内存表单源码接口");
    auto file = Str("installed/e/lib/isapi.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.enums == sdk.enums &&
                    lib.enumOrder == sdk.enumOrder,
                "互联网扩展类型、原版枚举和英文别名");
        for (int k : {1, 7}) {
            require(lib.props.value(k) == sdk.props.value(k) &&
                        lib.propTypes.value(k) == sdk.propTypes.value(k),
                    "互联网扩展保留字段 " + Str::number(k));
            for (int i : sdk.members.value(k)) {
                auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
                require(lib.members.value(k).contains(i) &&
                            lib.commands.value(i) == sdk.commands.value(i) && a.args == b.args &&
                            a.result == b.result && a.english == b.english && a.defaults == b.defaults &&
                            a.variadic == b.variadic,
                        "互联网扩展 SDK 槽位及签名 " + Str::number(i) + " " + sdk.commands.value(i));
            }
        }
        for (int i = 31; i <= 58; ++i)
            require(lib.commands.value(i).isEmpty(), "保留互联网扩展命令空位");
    }
    expectRun("isapi", R"ecc(
.局部变量 表单, 互联网扩展
.局部变量 其他, 互联网扩展
.局部变量 前, 文本型
.局部变量 后, 文本型
.局部变量 模板, 文本型
.局部变量 编码, 文本型
编码 ＝ 表单.编码文本 (“A a+b&~!*_-./中文”, )
调试输出 (编码)
调试输出 (表单.解码文本 (编码, ), 表单.解码文本 (“a%2Bb+c”, ))
调试输出 (表单.解码文本 (“x%GG%”, ), 表单.编码文本 (“a b”, 124), 表单.解码文本 (“a|b”, 124))
调试输出 (表单.据关键字找文本 (“a=1&b=hello+z%2B&b=2”, “b”, ), 表单.据关键字找文本 (“aa=5&a=value=x&A=1”, “a”, ))
调试输出 (表单.据关键字找文本 (“a=1|b=2”, “b”, 124), 表单.据关键字找文本 (“abc=12”, “ab”, ) ＝ “”)
调试输出 (表单.获取替换标志 (前, 后), 前 ＝ “”, 后 ＝ “”)
调试输出 (表单.设置替换标志 (, ), 表单.获取替换标志 (前, 后), 前, 后)
模板 ＝ “<!--$名$--><!--$名$-->”
调试输出 (表单.模板替换 (模板, “名”, “甲”), 模板)
调试输出 (表单.设置替换标志 (“{”, “}”), 其他.获取替换标志 (前, 后))
模板 ＝ “{a}-{a}-{b}”
调试输出 (表单.模板替换 (模板, “a”, “{b}”, “b”, “乙”), 模板)
调试输出 (表单.模板替换 (模板, “不存在”, “丙”), 模板)
调试输出 (表单.模板替换 (模板, “a”), 模板)
调试输出 (表单.写出文本 (“未初始化”), 表单.获取传入数据方法 () ＝ “”, 取字节集长度 (表单.读取字节集 (10)))
返回 (0)
)ecc",
              "A+a%2Bb%26%7E%21%2A_-.%2F%D6%D0%CE%C4\nA a+b&~!*_-./中文 a+b c\nx%GG% a|b a b\n"
              "hello+z%2B value=x\n2 真\n假 真 真\n真 真 <!--$ $-->\n真 甲<!--$名$-->\n真 假\n"
              "真 乙-{a}-{b}\n真 乙-{a}-{b}\n假 乙-{a}-{b}\n假 真 0\n");
    auto p = Project::create("内存表单", false);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 isapi
.程序集 内存请求
.子程序 _启动子程序, 整数型
.局部变量 表单, 互联网扩展
.局部变量 其他, 互联网扩展
.局部变量 状态, 文本型
.局部变量 头, 文本型
.局部变量 保持, 逻辑型
.局部变量 数据, 字节集
.局部变量 内容, 文本型
调试输出 (表单.初始化本地请求 (“GET”, “/示例”, “q=a%2Bb+c”, , ))
调试输出 (表单.获取传入数据方法 (), 表单.获取路径信息 (0), 表单.取服务器变量 (#服务器变量类型.内容长度), 表单.获取客户端字符串 ())
调试输出 (表单.解码文本 (表单.据关键字找文本 (表单.获取客户端字符串 (), “q”, ), ))
调试输出 (表单.获取路径信息 (1) ＝ “”, 表单.取本地错误 () ≠ “”, 其他.获取路径信息 (0) ＝ “”)
调试输出 (表单.取本地回复头 (状态, 头, 保持), 表单.写出回复头 (, , ), 表单.取本地回复头 (状态, 头, 保持), 保持)
数据 ＝ {228, 184, 173, 230, 150, 135}
调试输出 (表单.初始化本地请求 (“post”, “/form”, “p=1”, “text/plain; charset=utf-8”, 数据))
调试输出 (表单.取服务器变量 (#服务器变量类型.请求方法), 表单.获取内容类型 (), 表单.读取文本 (), 表单.取服务器变量 (#服务器变量类型.内容长度))
调试输出 (表单.读取字节集 (3) ＝ {228, 184, 173}, 表单.读取字节集 (100) ＝ 数据, 表单.取本地回复头 (状态, 头, 保持))
内容 ＝ “Content-Type: text/plain” ＋ #换行符 ＋ #换行符
调试输出 (表单.写出回复头 (“200 OK”, 内容, 真), 表单.写出文本 (“答”), 表单.写出字节集 ({0, 65, 0, 255}))
调试输出 (表单.取本地回复头 (状态, 头, 保持), 状态, 头 ＝ 内容, 保持)
调试输出 (表单.取本地回复数据 () ＝ 到字节集 (“答”) ＋ {0, 65, 0, 255}, 表单.写出回复头 (, , ))
调试输出 (表单.初始化本地请求 (“POST”, “/本地”, , , 到字节集 (“内容”)), 表单.读取文本 (), 取字节集长度 (表单.取本地回复数据 ()))
调试输出 (表单.初始化本地请求 (“GET”, “无效”, , , ), 表单.取本地错误 () ≠ “”, 表单.写出文本 (“无请求”))
返回 (0)
)ecc";
    expectNative(p, "真\nGET /示例 0 q=a%2Bb+c\na+b c\n真 真 真\n假 真 真 假\n真\n"
                    "POST text/plain; charset=utf-8 中文 6\n真 真 假\n真 真 真\n真 200 OK 真 真\n"
                    "真 假\n真 内容 0\n假 真 假\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        rejected = err.message.contains("扩展命令");
    }
    require(rejected, "内存请求扩展命令不可写回原版");
    source = R"ecc(.版本 2
.支持库 isapi
.程序集 本地
.子程序 _启动子程序, 整数型
.局部变量 表单, 互联网扩展
表单.初始化互联网扩展 (0)
返回 (0)
)ecc";
    try {
        compile(p, Output::Check);
    } catch (const Error &err) {
        require(err.message.contains("本地内存表单"), "无服务器上下文的编译诊断 " + err.message);
        return;
    }
    fail("本地表单不能初始化服务器上下文");
}
} // namespace e::test
