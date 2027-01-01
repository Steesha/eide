#include "local_origin.hpp"

namespace e::test {
void internetTests() {
    const auto lib = nativeLibrary("internet");
    require(lib.nativeSymbols.size() == 8 && lib.unavailableCommands.size() == 20 &&
                lib.implementations.value(7).file.endsWith("互联网.ecc"),
            "互联网源码接口");
    const Str path = "installed/e/lib/internet.fne";
    if (QFileInfo::exists(path)) {
        auto sdk = Library::fromFile(path);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor,
                "互联网支持库版本");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            require(lib.commands.value(i) == sdk.commands.value(i) && a.args == b.args &&
                        a.result == b.result && a.english == b.english && a.variadic == b.variadic &&
                        a.defaults == b.defaults,
                    "互联网命令原型 " + Str::number(i) + " " + sdk.commands.value(i));
        }
    }
    LocalOrigin origin;
    expectRun("internet",
              Str(R"ecc(
调试输出 (HTTP读文件 (“%1/bytes”) ＝ {65, 0, 66, 255})
调试输出 (HTTP读文件 (“%1/redirect”) ＝ {65, 0, 66, 255}, 取字节集长度 (HTTP读文件 (“%1/fail”)))
调试输出 (添加附件数据 ({0, 10}, “样本.dat”), 添加附件文件 (“缺失文件.bin”))
清除所有附件 ()
返回 (0)
)ecc")
                  .arg(origin.address()),
              "真\n真 0\n真 假\n");
    auto p = Project::create("离线草稿", false);
    auto &source = p.files[p.paths("源码").first()];
    source = Str(R"ecc(.版本 2
.支持库 internet
.支持库 pop3
.程序集 草稿
.子程序 _启动子程序, 整数型
.局部变量 信, 邮件信息
.局部变量 附件, 附件信息, , "0"
.局部变量 数据, 字节集
.局部变量 主题, 文本型
数据 ＝ HTTP读文件 (“%1/fail”)
调试输出 (取HTTP状态码 (), 取HTTP错误 () ≠ “”, 取字节集长度 (数据))
数据 ＝ HTTP读文件 (“%1/empty”)
调试输出 (取HTTP状态码 (), 取HTTP错误 () ＝ “”, 取字节集长度 (数据))
数据 ＝ HTTP读文件 (“file:///not-a-network-url”)
调试输出 (取HTTP状态码 (), 取HTTP错误 () ≠ “”, 取字节集长度 (数据))
数据 ＝ HTTP读文件 (“%1/redirect”)
调试输出 (取HTTP状态码 (), 取HTTP错误 () ＝ “”, 数据 ＝ {65, 0, 66, 255})
调试输出 (添加附件数据 (数据, “路径/附件.bin”), 添加附件数据 (数据, “错误” ＋ #换行符), 添加附件数据 (数据, “样本 甲.bin”))
写到文件 (“数据.txt”, {0, 255, 1})
调试输出 (添加附件文件 (“数据.txt”), 添加附件文件 (“%1/bytes”))
写到文件 (“数据.txt”, {1})
主题 ＝ “长主题测试中文和英文 abcdefghijk 跨行内容中文测试多行 12345”
信 ＝ 解析邮件 (生成邮件草稿 (主题, “正文甲”))
调试输出 (信.取主题 () ＝ 主题, 信.取文本内容 (), 信.取附件个数 ())
附件 ＝ 信.取附件 ()
调试输出 (附件 [1].取文件名 (), 附件 [1].取数据 () ＝ 数据, 附件 [2].取文件名 (), 附件 [2].取数据 () ＝ {0, 255, 1})
清除所有附件 ()
信 ＝ 解析邮件 (生成邮件草稿 (“”, “正文乙”))
调试输出 (信.取附件个数 (), 信.取文本内容 (), 附件 [1].取数据 () ＝ 数据)
调试输出 (取字节集长度 (生成邮件草稿 (“标题” ＋ #换行符 ＋ “Subject: 2”, “”)))
返回 (0)
)ecc")
                 .arg(origin.address())
                 .toUtf8();
    expectNative(p, "404 真 0\n204 真 0\n0 真 0\n200 真 真\n假 假 真\n真 假\n真 正文甲 2\n"
                    "样本 甲.bin 真 数据.txt 真\n0 正文乙 真\n0\n");
}
} // namespace e::test
