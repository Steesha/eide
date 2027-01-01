#include "port_test.hpp"

namespace e::test {
void btdownloadTests() {
    auto lib = nativeLibrary("btdownload");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.isEmpty() &&
                lib.nativeRecords == QSet<int>{2, 5, 7} && lib.nativeSymbols.size() == 3 &&
                lib.unavailableCommands.size() == 26 && lib.unavailableTypes.contains(1) &&
                lib.extensionCommands.size() == 1,
            "离线发布文件源码接口");
    auto file = Str("installed/e/lib/btdownload.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.memberEnglish == sdk.memberEnglish && lib.enums == sdk.enums &&
                    lib.enumOrder == sdk.enumOrder,
                "发布文件原版类型、枚举及英文别名");
        for (int k : {1, 2, 5, 7})
            require(lib.props.value(k) == sdk.props.value(k) &&
                        lib.propTypes.value(k) == sdk.propTypes.value(k),
                    "发布文件原版字段 " + Str::number(k));
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto a = lib.signatures.value(i), b = sdk.signatures.value(i);
            bool same = lib.commands.value(i) == sdk.commands.value(i) && a.args == b.args &&
                        a.result == b.result && a.english == b.english && a.defaults == b.defaults &&
                        a.variadic == b.variadic;
            for (int k : {1, 2, 5})
                same = same && lib.members.value(k).contains(i) == sdk.members.value(k).contains(i);
            require(same, "发布文件原版命令槽 " + Str::number(i) + " " + sdk.commands.value(i));
        }
    }
    // Both bencoded examples contain inert labels, no remote endpoints. The
    // SDK's file paths, array order and two info hashes are checked verbatim.
    expectRun(
        "btdownload", R"ecc(
.局部变量 项, 发布文件信息
.局部变量 副本, 发布文件信息
.局部变量 内容, 字节集
.局部变量 设置, 下载设置信息
.局部变量 任务, 任务信息
写到文件 (“one.torrent”, 到字节集 (“d8:announce7:offline13:announce-listll7:offlineel8:offline2ee7:comment2:ok10:created by1:u13:creation datei946728000e4:infod6:lengthi3e4:name5:a.bin12:piece lengthi32768e6:pieces20:01234567890123456789ee”))
项 ＝ 分析发布文件 (“one.torrent”)
调试输出 (项.服务器列表, 项.注释, 项.建立者, 项.文件目录或名称, 项.文件总长度, 项.每块长度, 项.块数)
调试输出 (取数组成员数 (项.文件长度), 取数组成员数 (项.文件名称), 项.效验码, 取年份 (项.建立时间))
写到文件 (“set.torrent”, 到字节集 (“d8:announce7:offline13:announce-listll7:offlineel8:offline2ee7:comment2:ok10:created by1:u13:creation datei946728000e4:infod5:filesld6:lengthi1e4:pathl1:a5:x.bineed6:lengthi2e4:pathl5:y.bineee4:name3:set12:piece lengthi32768e6:pieces20:01234567890123456789ee”))
项 ＝ 分析发布文件 (“set.torrent”)
副本 ＝ 项
项 ＝ 分析发布文件 (“one.torrent”)
调试输出 (副本.文件目录或名称, 副本.文件总长度, 取数组成员数 (副本.文件长度), 取数组成员数 (副本.文件名称), 副本.效验码)
调试输出 (副本.文件名称 [1], 副本.文件名称 [2], 副本.文件长度 [1], 副本.文件长度 [2])
写到文件 (“测试90.bin”, 到字节集 (“abc”))
调试输出 (制做发布文件 (, “测试90.bin”, “offline;offline2:90”, “.”, #块大小.KB32, “合成”, ))
项 ＝ 分析发布文件 (“测试90.torrent”)
调试输出 (项.服务器列表, 项.注释, 项.建立者, 项.文件目录或名称, 项.效验码)
内容 ＝ 到字节集 (“abcdefgh”)
.计次循环首 (13, )
    内容 ＝ 内容 ＋ 内容
.计次循环尾 ()
写到文件 (“many.bin”, 内容)
调试输出 (制做发布文件 (2, “many.bin”, “offline”, “./”, #块大小.KB32, , “作者”))
项 ＝ 分析发布文件 (“many.torrent”)
调试输出 (项.服务器列表 ＝ “”, 项.注释 ＝ “”, 项.建立者, 项.文件总长度, 项.块数, 项.效验码)
任务.最大连接数 ＝ #块大小.KB2048
设置.每地址连接数 ＝ 任务.最大连接数
调试输出 (设置.每地址连接数, #服务器日志.服务器地址, #上传下载日志.写入磁盘, #其它日志.下载已全部停止)
返回 (0)
)ecc",
        "offline:80;offline2:80; ok u a.bin 3 32768 1\n0 0 224becc914f3144396b5b0c64334cadb273f15b7 2000\n"
        "set 3 2 2 ed9a8f02e565d4847d9eec4ae9d36826fe068974\n\\a\\x.bin \\y.bin 1 2\n0\n"
        "offline:80;offline2:90; 合成 ebit 测试90.bin 6860b3948c76805bacd78782f5b979b8b88165bf\n0\n"
        "真 真 作者 65536 2 7e9382879965c5b674c635d825c7a9fd8eb707f7\n7 1 13 5\n");
    auto p = Project::create("本地发布", false);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 btdownload
.程序集 本地
.子程序 _启动子程序, 整数型
.局部变量 结果, 发布文件信息
写到文件 (“test.txt”, {1, 2, 3})
调试输出 (制做发布文件 (1, “.”, “offline”, “.”, 1, , ), 取发布文件错误信息 () ≠ “”)
调试输出 (制做发布文件 (, “test.txt”, “offline”, “.”, 8, , ), 文件是否存在 (“test.torrent”))
调试输出 (制做发布文件 (, “test.txt”, “offline”, “target.torrent”, 1, , ), 文件是否存在 (“target.torrent”))
写到文件 (“test.torrent”, {65, 66})
调试输出 (制做发布文件 (, “test.txt”, “offline”, “.”, 1, , ), 读入文件 (“test.torrent”) ＝ {65, 66})
结果 ＝ 分析发布文件 (“test.torrent”)
调试输出 (结果.文件总长度, 取数组成员数 (结果.文件名称), 取发布文件错误信息 () ≠ “”)
写到文件 (“bad.torrent”, 到字节集 (“d4:infod5:filesld6:lengthi1e4:pathl2:..5:x.bineee4:name3:set12:piece lengthi32768e6:pieces20:01234567890123456789ee”))
结果 ＝ 分析发布文件 (“bad.torrent”)
调试输出 (结果.效验码 ＝ “”, 寻找文本 (取发布文件错误信息 (), “路径”, , ) ＞ 0)
写到文件 (“bad.torrent”, 到字节集 (“d4:infod6:lengthi9e4:name1:x12:piece lengthi8e6:pieces20:01234567890123456789ee”))
结果 ＝ 分析发布文件 (“bad.torrent”)
调试输出 (结果.效验码 ＝ “”, 寻找文本 (取发布文件错误信息 (), “分块”, , ) ＞ 0)
写到文件 (“bad.torrent”, 到字节集 (“d4:infod6:lengthi9e6:lengthi1eee”))
结果 ＝ 分析发布文件 (“bad.torrent”)
调试输出 (结果.效验码 ＝ “”, 寻找文本 (取发布文件错误信息 (), “重复”, , ) ＞ 0)
写到文件 (“ok.bin”, {1, 2, 3})
调试输出 (制做发布文件 (, “ok.bin”, “offline”, “.”, 7, , ), 取发布文件错误信息 () ＝ “”)
结果 ＝ 分析发布文件 (“ok.torrent”)
调试输出 (结果.文件总长度, 结果.每块长度, 结果.块数, 取发布文件错误信息 () ＝ “”)
写到文件 (“large.torrent”, 到字节集 (“d4:infod5:filesld6:lengthi4294967299e4:pathl1:xeee4:name3:set12:piece lengthi2147483647e6:pieces60:012345678901234567890123456789012345678901234567890123456789ee”))
结果 ＝ 分析发布文件 (“large.torrent”)
调试输出 (结果.文件总长度, 结果.文件长度 [1], 结果.块数)
返回 (0)
)ecc";
    expectNative(p, "-1 真\n-1 假\n-3 假\n-3 真\n0 0 真\n真 真\n真 真\n真 真\n0 真\n3 2097152 1 真\n"
                    "4294967299 4294967299 3\n");
    bool rejected = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        rejected = err.message.contains("扩展命令");
    }
    require(rejected, "本地发布文件诊断不可写回原版");
    source = R"ecc(.版本 2
.支持库 btdownload
.程序集 本地
.子程序 _启动子程序, 整数型
.局部变量 任务, BT下载
返回 (0)
)ecc";
    try {
        compile(p, Output::Check);
    } catch (const Error &err) {
        require(err.message.contains("仅支持本地发布文件"), "BT 对象不可用诊断 " + err.message);
        return;
    }
    fail("离线元数据不应可创建下载任务对象");
}
} // namespace e::test
