#include "port_test.hpp"

namespace e::test {
void iconvTests() {
    auto api = nativeLibrary("iconv");
    require(api.commands.size() == 4 && api.constants.size() == 116 && api.implementations.size() == 4 &&
                api.signatures.value(0).english == "iconv" &&
                api.constantEnglish.value(4) == "Encoding_GB18030",
            "编码转换支持库保留原版命令和常量");
    for (int i = 0; i < 4; ++i) {
        auto impl = api.implementations.value(i);
        require(impl.line > 0 && impl.file.endsWith("编码转换.ecc") && QFileInfo(impl.file).isFile(),
                "编码转换命令缺少可浏览的实现");
    }
    expectRun("iconv", R"ecc(.局部变量 数据, 字节集
.局部变量 成功, 逻辑型
.局部变量 编码器, 整数型
数据 ＝ 编码转换 (到字节集 (“中文”), #编码_GBK, #编码_UTF_8, 成功)
调试输出 (取字节集长度 (数据), 成功, 到文本 (编码转换 (数据, #编码_UTF_8, #编码_GBK)))
调试输出 (取字节集长度 (编码转换 (数据, “不存在的编码”, #编码_GBK, 成功)), 成功)
编码器 ＝ 编码转换_打开 (#编码_UTF_8, #编码_GBK)
调试输出 (到文本 (编码转换_转换 (编码器, 数据)), 编码转换_关闭 (编码器))
调试输出 (取字节集长度 (编码转换_转换 (编码器, 数据, 成功)), 成功)
数据 ＝ 编码转换 ({149,50,130,54,149,48,133,50}, #编码_GB18030, #编码_UTF_8, 成功)
调试输出 (数据 ＝ {240,160,128,128,240,159,153,130}, 成功, 到文本 (编码转换 (数据, #编码_UTF_8, #编码_GB18030)))
数据 ＝ 编码转换 ({65}, #编码_UTF_8, #编码_GB18030, 成功)
调试输出 (数据 ＝ {65}, 成功)
数据 ＝ 编码转换 ({149,50,130,54,149,48,133}, #编码_GB18030, #编码_UTF_8, 成功)
调试输出 (取字节集长度 (数据), 成功)
数据 ＝ 编码转换 ({149,50,130,54,214,208}, #编码_GB18030, #编码_UTF_8, 成功)
调试输出 (数据 ＝ {240,160,128,128,228,184,173}, 成功)
数据 ＝ 编码转换 ({129,127}, #编码_GB18030, #编码_UTF_8, 成功)
调试输出 (取字节集长度 (数据), 成功)
返回 (0))ecc",
              "6 真 中文\n0 假\n中文 真\n0 假\n真 真 𠀀🙂\n真 真\n0 假\n真 真\n0 假\n");
}
} // namespace e::test
