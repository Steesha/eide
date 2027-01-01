#include "port_test.hpp"

namespace e::test {
void speechTests() {
    auto lib = nativeLibrary("ESpeechEngine");
    require(!lib.sourceProject.isEmpty() && lib.nativeSymbols.size() == 13 &&
                lib.nativeComponents.contains(2) &&
                lib.unavailableCommands.keys() == QList<int>{11, 12, 13, 14},
            "机读文本源码接口和识别组件诊断");
    const Str file = "installed/e/lib/ESpeechEngine.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.enums == sdk.enums && lib.enumOrder == sdk.enumOrder &&
                    lib.memberEnglish == sdk.memberEnglish && lib.props[2] == sdk.props[2] &&
                    lib.propTypes[2] == sdk.propTypes[2] && lib.events[2] == sdk.events[2] &&
                    lib.eventSignature(2, "识别到语音").args == sdk.eventSignature(2, "识别到语音").args,
                "文本语音 SDK 类型和事件");
        for (int owner : {1, 2})
            for (auto op : sdk.members[owner]) {
                auto a = lib.signatures.value(op), b = sdk.signatures.value(op);
                require(lib.members[owner].contains(op) &&
                            lib.commands.value(op) == sdk.commands.value(op) && a.result == b.result &&
                            a.args == b.args && a.english == b.english && a.defaults == b.defaults,
                        "文本语音方法 " + sdk.commands.value(op));
            }
    }
    auto p = Project::create("机读文本");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "标签1"}, {"类型", "标签"}, {"左边", 8}, {"顶边", 8}, {"宽度", 100}, {"高度", 26}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    // No positive speech request: all text inputs are empty, invalid or absent.
    // These tests never emit sound or ask for a recording device.
    source = R"ecc(.版本 2
.支持库 ESpeechEngine
.程序集 窗口程序集1
.程序集变量 反馈次数, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 朗读, 机读文本
.局部变量 声音, 文本型, , "0"
.局部变量 可用, 逻辑型
.局部变量 结果, 逻辑型
可用 ＝ 朗读.是否可用 ()
声音 ＝ 朗读.列举语音库 ()
调试输出 (可用 ＝ (取数组成员数 (声音) ＞ 0))
调试输出 (朗读.设置声音大小 (-1), 朗读.设置声音大小 (101), 朗读.设置语速 (-11), 朗读.设置语速 (11))
调试输出 (朗读.设置声音大小 (0) ＝ 可用, 朗读.设置语速 (0) ＝ 可用, 朗读.设置语音库 (“”))
调试输出 (朗读.文本到语音 (#文本语音常量.字符串, “”, , 标签1), 朗读.文本到语音 (7, “无效类别”))
调试输出 (朗读.文本到语音 (#文本语音常量.文本文件名, “不存在.txt”, -1))
写到文件 (“空白.xml”, {60, 115, 112, 101, 97, 107, 47, 62})
调试输出 (朗读.文本到语音 (#文本语音常量.XML文件名, “空白.xml”, 100), 朗读.输出声音文件 (0, “”, “空.wav”))
调试输出 (朗读.停止发音 (), 朗读.暂停发音 (), 朗读.恢复发音 (), 反馈次数)
结果 ＝ 朗读.重新创建并初始化 ()
调试输出 (结果 ＝ 朗读.是否可用 (), #文本语音常量.中文识别, #文本语音常量.程序作用域)
结束 ()

.子程序 _标签1_反馈事件, 整数型
.参数 事件, 整数型
.参数 内容, 整数型
反馈次数 ＝ 反馈次数 ＋ 1
返回 (0)
)ecc";
    expectProject(p, "真\n假 假 假 假\n真 真 假\n假 假\n假\n假 假\n假 假 假 0\n真 0 1\n");
    source = R"ecc(.版本 2
.支持库 ESpeechEngine
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 识别, 语音识别
识别.创建 (#文本语音常量.中文识别, #文本语音常量.程序作用域)
结束 ()
)ecc";
    try {
        compile(p, Output::Check);
    } catch (const Error &error) {
        require(error.message.contains("语音识别"), "语音识别不可用诊断 " + error.message);
        return;
    }
    fail("缺少本地语音识别后端时不能启动识别");
}
} // namespace e::test
