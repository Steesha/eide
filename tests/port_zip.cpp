#include "port_test.hpp"
#include <QDataStream>
#include <QTemporaryDir>

namespace e::test {
namespace {
// Independent, single-member ZIP fixture. The payload is "abc", stored or
// encoded as a raw DEFLATE stream. Keep the compressed bytes fixed when
// testing untrusted metadata so the production writer isn't involved.
Bytes zipFixture(const Bytes &name, quint32 attrs = 0, quint32 size = 3, quint32 crc = 0x352441c2,
                 quint16 flags = 0, quint16 method = 0) {
    const auto data = method ? Bytes::fromHex("4b4c4a0600") : Bytes("abc");
    Bytes bytes;
    QDataStream out(&bytes, QIODevice::WriteOnly);
    out.setByteOrder(QDataStream::LittleEndian);
    auto fields = [&] {
        out << quint16(20) << flags << method << quint32(0) << crc << quint32(data.size()) << size
            << quint16(name.size()) << quint16(0);
    };
    out << quint32(0x04034b50);
    fields();
    out.writeRawData(name.constData(), name.size());
    out.writeRawData(data.constData(), data.size());
    auto start = quint32(bytes.size());
    out << quint32(0x02014b50) << quint16(0x0314);
    fields();
    out << quint16(0) << quint16(0) << quint16(0) << attrs << quint32(0);
    out.writeRawData(name.constData(), name.size());
    auto length = quint32(bytes.size()) - start;
    out << quint32(0x06054b50) << quint32(0) << quint16(1) << quint16(1) << length << start << quint16(0);
    return bytes;
}
} // namespace

void zipTests() {
    auto gzip = Project::create("内存 GZIP", false);
    gzip.files[gzip.paths("源码").first()] = R"ecc(.版本 2
.支持库 ePlatform
.程序集 回归
.子程序 _启动子程序, 整数型
.局部变量 普通, 字节集
.局部变量 带头, 字节集
.局部变量 输入, 字节集
.局部变量 压缩, 字节集
.局部变量 错误, 字节集
.局部变量 i, 整数型
.局部变量 通过, 逻辑型
' 独立编码的 abc，第二段带额外字段、名称、注释和头校验。
普通 ＝ {31,139,8,0,0,0,0,0,0,255,75,76,74,6,0,194,65,36,53,3,0,0,0}
带头 ＝ {31,139,8,30,0,0,0,0,0,3,3,0,1,2,3,97,46,116,120,116,0,97,98,99,0,183,99,75,76,74,6,0,194,65,36,53,3,0,0,0}
调试输出 (平台解压GZIP (带头) ＝ 到字节集 (“abc”), 平台解压GZIP (普通 ＋ 带头) ＝ 到字节集 (“abcabc”))
输入 ＝ 取重复字节集 (65537, {0,1,2,3,255})
压缩 ＝ 平台压缩GZIP (输入)
调试输出 (取字节集左边 (压缩, 3) ＝ {31,139,8}, 取字节集长度 (压缩) ＜ 1000, 平台解压GZIP (压缩) ＝ 输入)
调试输出 (取字节集长度 (平台压缩GZIP ({})) ＝ 20, 平台解压GZIP (平台压缩GZIP ({}) ＋ 普通) ＝ 到字节集 (“abc”))
通过 ＝ 真
.计次循环首 (取字节集长度 (带头) － 1, i)
    .如果真 (平台解压GZIP (取字节集左边 (带头, i)) ≠ {})
        通过 ＝ 假
    .如果真结束
.计次循环尾 ()
调试输出 (通过, 平台解压GZIP (普通 ＋ {1}) ＝ {})
错误 ＝ 带头
错误[26] ＝ 0
调试输出 (平台解压GZIP (错误) ＝ {}, 平台解压GZIP (普通 ＋ 错误) ＝ {})
错误 ＝ 普通
错误[16] ＝ 0
调试输出 (平台解压GZIP (错误) ＝ {})
错误 ＝ 普通
错误[20] ＝ 255
调试输出 (平台解压GZIP (错误) ＝ {})
返回 (0)
)ecc";
    expectNative(gzip, "真 真\n真 真 真\n真 真\n真 真\n真 真\n真\n真\n");

    const auto data = nativeLibrary("dp1");
    require(data.implementations.size() == 3 && data.unavailableCommands.size() == 4 &&
                data.constantDefinitions.size() == 2,
            "数据处理方法和保留接口");
    if (QFileInfo::exists("installed/e/lib/dp1.fne")) {
        auto sdk = Library::fromFile("installed/e/lib/dp1.fne");
        require(data.guid == sdk.guid && data.commands == sdk.commands && data.group == sdk.group &&
                    data.constants == sdk.constants && data.constantValues == sdk.constantValues,
                "数据处理库原版方法、分组和常量");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = data.signatures.value(i), b = sdk.signatures.value(i);
            require(a.english == b.english && a.args == b.args && a.result == b.result &&
                        a.defaults == b.defaults,
                    "数据处理签名 " + data.commands[i]);
        }
    }
    expectRun("dp1", R"ecc(.局部变量 原文, 字节集
.局部变量 包, 字节集
.局部变量 截断, 字节集
.局部变量 长度, 整数型
.局部变量 下标, 整数型
调试输出 (压缩数据 ({}) ＝ {13, 15, 62, 3, 0, 0, 0, 0}, 解压数据 (压缩数据 ({})) ＝ {})
.计次循环首 (3, 下标)
    长度 ＝ 65534 ＋ 下标
    原文 ＝ 取空白字节集 (长度)
    原文 [长度] ＝ 177
    包 ＝ 压缩数据 (原文)
    调试输出 (取字节集长度 (包) ＜ 长度, 解压数据 (包) ＝ 原文)
.计次循环尾 ()
原文 ＝ 取重复字节集 (32769, {0, 1, 255, 2})
包 ＝ 压缩数据 (原文)
截断 ＝ 取字节集左边 (包, 取字节集长度 (包) － 1)
调试输出 (解压数据 (包) ＝ 原文, 解压数据 (截断) ＝ {}, 解压数据 (包 ＋ {1}) ＝ {})
包 [5] ＝ 3
调试输出 (解压数据 (包) ＝ {})
包 [5] ＝ 5
调试输出 (解压数据 (包) ＝ {})
包 ＝ {13, 15, 62, 3, 3, 0, 0, 0, 120, 156, 75, 76, 74, 6, 0, 2, 77, 1, 39}
调试输出 (到文本 (解压数据 (包)))
包 [19] ＝ 0
调试输出 (解压数据 (包) ＝ {})
包 [19] ＝ 39
包 [5] ＝ 0
包 [8] ＝ 32
调试输出 (解压数据 (包) ＝ {})
包 [5] ＝ 3
包 [8] ＝ 0
包 [1] ＝ 0
调试输出 (解压数据 (包) ＝ {})
返回 (0)
)ecc",
              "真 真\n真 真\n真 真\n真 真\n真 真 真\n真\n真\nabc\n真\n真\n真\n");
    const auto api = nativeLibrary("eCompress");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size() == 5 &&
                api.nativeTypes.value(1) == "e_zip_new" && api.nativeComponents.contains(1) &&
                api.sourceOwners.value(4) == 0 &&
                api.events.value(1) == QStringList{"压缩进度", "解压缩进度"},
            "ZIP 源码库的组件、全局命令与进度事件");
    const Str sdkPath = "installed/e/lib/eCompress.fne";
    if (QFileInfo::exists(sdkPath)) {
        const auto sdk = Library::fromFile(sdkPath);
        require(api.guid == sdk.guid && api.major == sdk.major && api.minor == sdk.minor &&
                    api.types == sdk.types && api.typeEnglish == sdk.typeEnglish &&
                    api.members.value(1) == sdk.members.value(1) &&
                    api.events.value(1) == sdk.events.value(1),
                "ZIP 原版类型、版本、成员顺序");
        for (int i = 0; i < 5; ++i) {
            auto a = api.signatures.value(i), b = sdk.signatures.value(i);
            require(api.commands.value(i) == sdk.commands.value(i) && a.result == b.result &&
                        a.args == b.args && a.english == b.english && a.defaults == b.defaults &&
                        api.implementations.value(i).line > 0,
                    "ZIP 原版命令 " + sdk.commands.value(i));
        }
        for (const auto &name : sdk.events.value(1)) {
            auto a = api.eventSignature(1, name), b = sdk.eventSignature(1, name);
            require(a.result == b.result && a.args == b.args, "ZIP 原版事件 " + name);
        }
    }
    expectRun("eCompress", R"ecc(.局部变量 包, ZIP压缩
.局部变量 内容, 字节集
.局部变量 数据, 字节集
调试输出 (包.压缩 (“不存在”, “无.zip”), 包.解压 (“无.zip”, “无”), 取文本长度 (包.取进度提示 ()))
调试输出 (包.字节集压缩 ({}, “空.zip”, “空.txt”), 包.字节集压缩 ({1}, “无.zip”, “../越界”))
内容 ＝ 取重复字节集 (50000, {1, 2, 3, 255})
调试输出 (包.字节集压缩 (内容, “包.zip”, “子目录\一.bin”), 取文本长度 (包.取进度提示 ()))
数据 ＝ 读入文件 (“包.zip”)
调试输出 (取字节集长度 (数据) ＜ 1024, 取字节集中间 (数据, 7, 4) ＝ {0, 0, 8, 0}, 取字节集中间 (数据, 31, 6) ＝ 到字节集 (“子目录”))
调试输出 (包.解压 (“包.zip”, “目录”), 读入文件 (“目录/子目录/一.bin”) ＝ 内容, 取文本长度 (包.取进度提示 ()) ＞ 0)
调试输出 (写到文件 (“目录/空.txt”, {}), 创建目录 (“目录/空文件夹”))
置压缩解压UTF8字符集 (真)
调试输出 (包.压缩 (“目录”, “整个.zip”), 包.压缩 (“目录/子目录/一.bin”, “单独.zip”))
数据 ＝ 读入文件 (“整个.zip”)
调试输出 (取字节集中间 (数据, 7, 2) ＝ {0, 8})
置压缩解压UTF8字符集 (假)
调试输出 (包.解压 (“整个.zip”, “还原”), 读入文件 (“还原/子目录/一.bin”) ＝ 内容, 文件是否存在 (“还原/空.txt”), 取文件尺寸 (“还原/空.txt”), 文件是否存在 (“还原/空文件夹”))
调试输出 (包.解压 (“单独.zip”, “还原”), 读入文件 (“还原/一.bin”) ＝ 内容)
调试输出 (写到文件 (“还原/一.bin”, {9}), 包.解压 (“单独.zip”, “还原”), 读入文件 (“还原/一.bin”) ＝ 内容)
返回 (0))ecc",
              "-1 -1 0\n0 -1\n1 0\n真 真 真\n1 真 真\n真 真\n1 1\n真\n1 真 真 0 真\n1 真\n真 1 真\n");

    // 乗 is 81 5C in GB18030. Its second byte must not become a separator.
    // Switch the global encoding during a callback, then use another object.
    auto component = Project::create("ZIP 进度与取消");
    const auto window = component.paths("窗口").first();
    auto form = json(component.files[window]);
    form["组件"] = List{Json{{"名称", "压缩包1"}, {"类型", "ZIP压缩"}, {"宽度", 32}, {"高度", 32}}};
    component.files[window] = dump(form);
    component.files[component.paths("源码").first()] = R"ecc(.版本 2
.支持库 eCompress
.程序集 窗口程序集1
.程序集变量 允许完成, 逻辑型
.程序集变量 内层结果, 整数型
.程序集变量 提示未变, 逻辑型
.程序集变量 进度, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 副本, ZIP压缩
.局部变量 内容, 字节集
内容 ＝ 取重复字节集 (80000, {1, 2, 255})
写到文件 (“目标.zip”, {1,0,3})
调试输出 (压缩包1.字节集压缩 (内容, “目标.zip”, “子\乗.bin”), 读入文件 (“目标.zip”) ＝ {1,0,3}, 内层结果, 提示未变, 进度 ＞ 0 且 进度 ＜ 100)
允许完成 ＝ 真
置压缩解压UTF8字符集 (假)
调试输出 (压缩包1.字节集压缩 (内容, “目标.zip”, “子\乗.bin”), 进度, 压缩包1.取进度提示 () ＝ “”)
调试输出 (副本.字节集压缩 ({4}, “另一份.zip”, “中文.txt”), 取字节集中间 (读入文件 (“目标.zip”), 7, 2) ＝ {0,0}, 取字节集中间 (读入文件 (“另一份.zip”), 7, 2) ＝ {0,8})
置压缩解压UTF8字符集 (假)
创建目录 (“还原”)
创建目录 (“还原/子”)
写到文件 (“还原/子/乗.bin”, {8,0,7})
允许完成 ＝ 假
调试输出 (压缩包1.解压 (“目标.zip”, “还原”), 读入文件 (“还原/子/乗.bin”) ＝ {8,0,7}, 内层结果, 提示未变, 进度 ＞ 0 且 进度 ＜ 100)
允许完成 ＝ 真
调试输出 (本窗口.压缩包1.解压 (“目标.zip”, “还原”), 进度, 读入文件 (“还原/子/乗.bin”) ＝ 内容)
调试输出 (压缩包1.取进度提示 () ≠ “”, 压缩包1.解压 (“还原”, “无效”), 压缩包1.取进度提示 () ＝ “”)
调试输出 (压缩包1.字节集压缩 ({}, “无效.zip”, “../不可写”), 压缩包1.字节集压缩 ({1}, “无效.zip”, “NUL.txt”), 文件是否存在 (“无效.zip”))
结束 ()

.子程序 _压缩包1_压缩进度, 逻辑型
.参数 已完成百分比, 整数型
进度 ＝ 已完成百分比
.如果真 (进度 ＝ 0)
    内层结果 ＝ 压缩包1.解压 (“”, “”)
    提示未变 ＝ 压缩包1.取进度提示 () ＝ “子/乗.bin”
    置压缩解压UTF8字符集 (真)
.如果真结束
返回 (允许完成 或 进度 ＝ 0)

.子程序 _压缩包1_解压缩进度, 逻辑型
.参数 已完成百分比, 整数型
进度 ＝ 已完成百分比
.如果真 (进度 ＝ 0)
    内层结果 ＝ 压缩包1.压缩 (“”, “”)
    提示未变 ＝ 寻找文本 (压缩包1.取进度提示 (), “乗.bin”, , ) ＞ 0
.如果真结束
返回 (允许完成 或 进度 ＝ 0)
)ecc";
    expectProject(component,
                  "0 真 0 真 真\n1 100 真\n1 真 真\n0 真 0 真 真\n1 100 真\n真 -1 真\n-1 -1 假\n");

    QTemporaryDir temp;
    require(temp.isValid(), "无法创建 ZIP 测试目录");
    int count = 0;
    auto fixture = [&](const Bytes &data) {
        auto path = temp.filePath(Str::number(++count) + ".zip");
        QFile file(path);
        require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(),
                "无法写入 ZIP 测试数据");
        return quote(path);
    };
    auto extract = [&](const Bytes &data) {
        return "包.解压 (" + fixture(data) + ", “结果”)";
    };
    Str body = ".局部变量 包, ZIP压缩\n";
    body += "调试输出 (" + extract(zipFixture("a.txt")) + ", 到文本 (读入文件 (“结果/a.txt”)))\n";
    body += "调试输出 (" + extract(zipFixture("中文", 0, 3, 0x352441c2, 0x800, 8)) +
            ", 到文本 (读入文件 (“结果/中文”)))\n";
    QStringList rejected;
    for (const auto &name :
         {"../escape", "..\\escape", "/absolute", "C:/absolute", "x/../../escape", "a:b", "NUL.txt"})
        rejected << extract(zipFixture(name));
    rejected << extract(zipFixture("link", 0120777u << 16))
             << extract(zipFixture("huge", 0, 0x7fffffff, 0x352441c2, 0, 8))
             << extract(zipFixture("wrong-size", 0, 1, 0x352441c2, 0, 8))
             << extract(zipFixture("a.txt", 0, 3, 0))
             << extract(zipFixture("encrypted", 0, 3, 0x352441c2, 1))
             << extract(zipFixture("truncated").chopped(1));
    body += "调试输出 (" + rejected.join(", ") + ")\n";
    body += "调试输出 (文件是否存在 (“escape”), 到文本 (读入文件 (“结果/a.txt”)))\n";
    Str expected = "1 abc\n1 abc\n" + Str("0 ").repeated(rejected.size() - 1) + "0\n假 abc\n";
#ifndef Q_OS_WIN
    auto target = temp.filePath("目标");
    require(QDir().mkdir(target) && QFile::link(temp.path(), target + "/link"),
            "无法创建 ZIP 链接测试目录");
    body += "调试输出 (包.解压 (" + fixture(zipFixture("link/outside")) + ", " + quote(target) + "))\n";
    expected += "0\n";
#endif
    expectRun("eCompress", body + "返回 (0)", expected);
    require(!QFileInfo::exists(temp.filePath("outside")), "解压写入了目标目录之外");
}
} // namespace e::test
