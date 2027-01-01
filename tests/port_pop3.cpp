#include "port_test.hpp"

namespace e::test {
namespace {
Str mailBytes(const Bytes &source) {
    QStringList fields;
    for (auto b : source)
        fields << Str::number(uchar(b));
    return "{" + fields.join(',') + "}";
}
// Synthetic headers and scalar payloads only. Neither the tests nor the
// implementation contact a server or launch a viewer for the HTML part.
Bytes sampleMail() {
    return "From: =?UTF-8?B?5byg5LiJ?= <sender@example.invalid>\r\n"
           "Reply-To: Replies <reply@example.invalid>\r\n"
           "Subject: =?utf-8?B?5rWL6K+V?=\r\n =?utf-8?Q?_A=2BB?=\r\n"
           "Message-ID: <sample-1@example.invalid>\r\n"
           "Date: Mon, 01 Jan 2024 21:10:05 +0800\r\n"
           "MIME-Version: 1.0\r\nContent-Type: multipart/mixed; boundary=\"parts\"\r\n"
           "\r\nPreamble\r\n--parts\r\nContent-Type: multipart/related; boundary=rel\r\n\r\n"
           "--rel\r\nContent-Type: multipart/alternative; boundary=alt\r\n\r\n"
           "--alt\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Transfer-Encoding: quoted-printable\r\n\r\n"
           "=E4=BD=A0=\r\n=E5=A5=BD\r\n"
           "--alt\r\nContent-Type: text/html; charset=utf-8\r\n\r\n<b>Hi</b>\r\n--alt--\r\n"
           "--rel\r\nContent-Type: application/octet-stream; name=\"inline.dat\"\r\n"
           "Content-Disposition: inline\r\nContent-ID: <part-1>\r\nContent-Transfer-Encoding: base64\r\n\r\n"
           "AAEC\r\n--rel--\r\n"
           "--parts\r\nContent-Type: application/octet-stream\r\n"
           "Content-Disposition: attachment;\r\n filename*0*=utf-8''%E6%96;\r\n filename*1*=%87%E6%A1%A3.bin\r\n"
           "Content-Transfer-Encoding: Base64\r\n\r\n"
           "QQBC\r\n/w==\r\n--parts--\r\nEpilogue\r\n";
}
} // namespace
void pop3Tests() {
    auto lib = nativeLibrary("pop3");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 2 && lib.nativeSymbols.size() == 27 &&
                lib.extensionCommands.size() == 3 &&
                lib.unavailableCommands.keys() == QList<int>{0, 1, 2, 10, 11, 24, 25, 31, 32},
            "离线邮件接口范围");
    auto file = Str("installed/e/lib/pop3.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.props.value(1) == sdk.props.value(1) &&
                    lib.propTypes.value(1) == sdk.propTypes.value(1) &&
                    lib.props.value(2) == sdk.props.value(2) &&
                    lib.propTypes.value(2) == sdk.propTypes.value(2),
                "邮件信息与附件信息类型布局");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            require(lib.commands.value(i) == sdk.commands.value(i) && a.args == b.args &&
                        a.result == b.result && a.english == b.english && a.defaults == b.defaults &&
                        a.variadic == b.variadic &&
                        lib.members.value(1).contains(i) == sdk.members.value(1).contains(i) &&
                        lib.members.value(2).contains(i) == sdk.members.value(2).contains(i),
                    "邮件 SDK 槽位及签名 " + Str::number(i) + " " + sdk.commands.value(i));
        }
    }
    expectRun("pop3", R"ecc(
.局部变量 邮件, 邮件信息
.局部变量 附件, 附件信息, , "0"
.局部变量 数量, 整数型
.局部变量 字节数, 整数型
调试输出 (获取邮件信息 (数量, 字节数), 取邮件错误信息 () ≠ “”)
邮件 ＝ 接收邮件 (1)
附件 ＝ 邮件.取附件 ()
调试输出 (邮件.取大小 (), 邮件.取附件个数 (), 取数组成员数 (附件), 邮件.取主题 () ＝ “”)
返回 (0)
)ecc",
              "假 真\n0 0 0 真\n");
    auto p = Project::create("离线邮件", false);
    auto &source = p.files[p.paths("源码").first()];
    auto first = sampleMail();
    Bytes second = "From: Second <b@example.invalid>\nSubject: second\nX-UIDL: local-2\n"
                   "Content-Type: text/plain; charset=gb2312\n\nline 1\nline 2\n";
    second += Bytes::fromHex("d6d0cec4");
    source = Str(R"ecc(.版本 2
.支持库 pop3
.程序集 本地邮件测试
.子程序 _启动子程序, 整数型
.局部变量 甲, 邮件信息
.局部变量 乙, 邮件信息
.局部变量 预览, 邮件信息
.局部变量 附件, 附件信息, , "0"
.局部变量 副本, 附件信息
.局部变量 数量, 整数型
.局部变量 总量, 整数型
.局部变量 长度, 整数型
.局部变量 大小表, 整数型, , "0"
.局部变量 序号, 文本型
.局部变量 标识表, 文本型, , "0"
.局部变量 原件, 字节集
.局部变量 第二封, 字节集
.局部变量 时间, 日期时间型
原件 ＝ %1
第二封 ＝ %2
甲 ＝ 解析邮件 (原件)
调试输出 (取邮件错误信息 () ＝ “”, 甲.取大小 () ＝ 取字节集长度 (原件), 到字节集 (甲.取原始信息 ()) ＝ 原件)
调试输出 (甲.取主题 (), 甲.取发件人名称 (), 甲.取发件人地址 (), 甲.取回复地址 ())
时间 ＝ 甲.取日期 ()
调试输出 (取年份 (时间), 取月份 (时间), 取日 (时间), 取小时 (时间), 取分钟 (时间), 取秒 (时间))
调试输出 (甲.取文本内容 (), 甲.取超文本内容 (), 甲.取附件个数 ())
附件 ＝ 甲.取附件 ()
调试输出 (取数组成员数 (附件), 附件 [1].取大小 (), 附件 [1].取文件名 (), 附件 [1].取是否嵌入式附件 (), 附件 [1].取数据 () ＝ {0, 1, 2})
副本 ＝ 附件 [2]
调试输出 (副本.取名称 (), 副本.取类型 (), 副本.取编码方式 (), 副本.取是否嵌入式附件 (), 副本.取数据 () ＝ {65, 0, 66, 255})
写到文件 (“本地.eml”, 第二封)
乙 ＝ 打开本地邮件 (“本地.eml”, 真)
调试输出 (乙.取主题 (), 寻找文本 (乙.取文本内容 (), “中文”, , ) ＞ 0, 乙.取附件个数 ())
调试输出 (获取邮件信息 (数量, 总量), 数量, 总量 ＝ 取字节集长度 (原件) ＋ 取字节集长度 (第二封))
调试输出 (获取邮件大小 (, 大小表, 数量), 取数组成员数 (大小表), 大小表 [1] ＝ 甲.取大小 (), 大小表 [2] ＝ 乙.取大小 ())
调试输出 (获取邮件大小 (2, 长度, ), 长度 ＝ 乙.取大小 (), 获取邮件大小 (1, 大小表, ), 取数组成员数 (大小表))
调试输出 (接收邮件序号 (, 标识表), 标识表 [1], 标识表 [2])
调试输出 (接收邮件序号 (2, 序号), 序号)
预览 ＝ 接收邮件前几行 (2, 0)
调试输出 (预览.取主题 (), 预览.取文本内容 () ＝ “”)
预览 ＝ 接收邮件前几行 (2, 1)
调试输出 (预览.取文本内容 () ＝ “line 1” ＋ 字符 (10))
预览 ＝ 接收邮件 (1)
调试输出 (预览.取主题 () ＝ 甲.取主题 (), 预览.取大小 () ＝ 甲.取大小 ())
预览 ＝ 解析邮件 ({65, 66})
调试输出 (预览.取大小 (), 取邮件错误信息 () ≠ “”, 获取邮件信息 (数量, 总量), 数量)
预览 ＝ 打开本地邮件 (“缺失.eml”)
调试输出 (预览.取大小 (), 取邮件错误信息 () ≠ “”, 获取邮件大小 (3, 长度, ), 长度 ＝ 乙.取大小 ())
清空本地邮件 ()
调试输出 (获取邮件信息 (数量, 总量), 甲.取主题 (), 副本.取大小 ())
乙 ＝ 解析邮件 (到字节集 (“Subject: plain” ＋ #换行符 ＋ #换行符 ＋ “simple”))
调试输出 (乙.取文本内容 (), 乙.取附件个数 (), 接收邮件序号 (1, 序号), 序号)
预览 ＝ 解析邮件 (到字节集 (“Content-Transfer-Encoding: base64” ＋ #换行符 ＋ #换行符 ＋ “***”))
调试输出 (预览.取大小 (), 取邮件错误信息 () ≠ “”, 获取邮件信息 (数量, 总量), 数量)
预览 ＝ 接收邮件前几行 (1, -1)
调试输出 (预览.取大小 (), 取邮件错误信息 () ≠ “”)
返回 (0)
)ecc")
                 .arg(mailBytes(first), mailBytes(second))
                 .toUtf8();
    expectNative(
        p, "真 真 真\n测试 A+B 张三 sender@example.invalid reply@example.invalid\n2024 1 1 21 10 5\n"
           "你好 <b>Hi</b> 2\n2 3 inline.dat 真 真\n文档.bin application/octet-stream base64 假 真\n"
           "second 真 0\n真 2 真\n真 2 真 真\n真 真 真 2\n真 sample-1@example.invalid local-2\n真 local-2\n"
           "second 真\n真\n真 真\n0 真 真 2\n0 真 假 真\n假 测试 A+B 4\n"
           "simple 0 假 local-2\n0 真 真 1\n0 真\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &error) {
        rejected = error.message.contains("扩展命令");
    }
    require(rejected, "离线邮件扩展命令不能写回原版");
    source = R"ecc(.版本 2
.支持库 pop3
.程序集 离线
.子程序 _启动子程序, 整数型
断开收信服务器 ()
返回 (0)
)ecc";
    try {
        compile(p, Output::Check);
    } catch (const Error &error) {
        require(error.message.contains("离线邮件"), "邮件离线命令诊断 " + error.message);
        return;
    }
    fail("离线邮件不能连接服务器");
}
} // namespace e::test
