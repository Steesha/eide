#include "port_test.hpp"

namespace e::test {
void consoleTests() {
    auto lib = nativeLibrary("console");
    require(!lib.sourceProject.isEmpty() && lib.nativeTypes.size() == 1 && lib.nativeSymbols.size() == 10 &&
                lib.implementations.size() == 10 && lib.enums.value(2).size() == 16,
            "控制台操作支持库的公开方法和颜色数量");
    const auto file = Str("installed/e/lib/console.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.enums == sdk.enums && lib.enumOrder == sdk.enumOrder && lib.group == sdk.group &&
                    lib.commands == sdk.commands && lib.members == sdk.members,
                "控制台操作支持库原版类型和颜色编号");
        for (int i = 0; i < sdk.commands.size(); ++i) {
            auto original = sdk.signatures.value(i);
            if (!original.abi || (original.abi->flags & 12))
                continue;
            auto port = lib.signatures.value(i);
            require(lib.nativeSymbols.contains(i) && lib.implementations.value(i).line > 0 &&
                        lib.members.value(1).contains(i) && lib.commands[i] == sdk.commands[i] &&
                        port.abi && port.result == original.result && port.args == original.args &&
                        port.english == original.english && port.defaults == original.defaults,
                    Str("控制台操作支持库原版方法 %1 %2").arg(i).arg(sdk.commands[i]));
        }
    }
    expectRun("console", R"ecc(.局部变量 屏, 控制台对象
调试输出 (屏.输出 (, 5, , 0, , “不输出”), 屏.输出 (7, , , , 17, “也不输出”))
屏.输出 (3, , , , , “甲”)
屏.输出 (, 3, , #控制台颜色.黑色, #控制台颜色.白色, “乙”)
调试输出 (屏.输入 (, , , , , 真, 0) ＝ “”, 屏.输入 (, , , , , 假, 0), 屏.输入 ())
返回 (0))ecc",
              "假 假\n甲乙真 X yz\n", "Xyz\n");
    // Both streams are redirected. No escape sequences, prompt echoes or
    // cursor queries should appear on stdout or consume input bytes.
    expectRun("console", R"ecc(
.局部变量 屏幕, 控制台对象
.局部变量 副本, 控制台对象
.局部变量 列, 整数型
.局部变量 行, 整数型
.局部变量 成功, 逻辑型
副本 ＝ 屏幕
屏幕.清屏 ()
调试输出 (#控制台颜色.黑色, #控制台颜色.银白, #控制台颜色.红色, #控制台颜色.白色)
列 ＝ 1
行 ＝ 1
屏幕.取显示区大小 (列, 行)
调试输出 (列, 行, 屏幕.置光标位置 (0, 0), 屏幕.取光标位置 (列, 行))
调试输出 (屏幕.隐藏光标 (), 副本.显示光标 (), 屏幕.填充背景颜色 (0, 0, #控制台颜色.绿色, 2), 屏幕.填充字符 (2, 1, “星号”, 4))
成功 ＝ 屏幕.输出 (0, 0, 真, #控制台颜色.黄色, #控制台颜色.藏青, “首行”)
调试输出 (成功)
副本.输出 (, , , , , “输入=”)
调试输出 (屏幕.输入 ())
调试输出 (屏幕.输入 (, , , 假, , 假, ), 副本.输入 (, , 真, 真, “*”, 真, 3), 屏幕.输入 ())
调试输出 (取文本长度 (屏幕.输入 ()))
返回 (0))ecc",
              "1 8 10 16\n0 0 假 假\n假 假 -1 -1\n首行真\n输入=你好\n易 abc de\n0\n", "你好\r\n易abcde\n");
}
} // namespace e::test
