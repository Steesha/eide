#include "port_test.hpp"
#include "libs/catalog.hpp"

namespace e::test {
void endpointsTests() {
    auto core = catalog::wedbLibrary();
    require(core.widgetTypes.contains(35) && core.widgetTypes.contains(37) && core.widgetTypes.contains(38),
            "网络组件注册");
    const Str sdkPath = "installed/e/lib/krnln.fne";
    if (QFileInfo::exists(sdkPath)) {
        auto original = Library::fromFile(sdkPath);
        for (int i : {35, 36, 37, 38}) {
            require(core.types.value(i - 1) == original.types.value(i - 1) &&
                        core.typeEnglish.value(i - 1) == original.typeEnglish.value(i - 1) &&
                        core.members.value(i) == original.members.value(i) &&
                        core.events.value(i) == original.events.value(i) &&
                        core.props.value(i) == original.props.value(i) &&
                        core.propTypes.value(i) == original.propTypes.value(i) &&
                        core.memberEnglish.value(i) == original.memberEnglish.value(i),
                    "网络组件 SDK 类型和事件 " + Str::number(i));
            for (int op : original.members.value(i)) {
                const auto a = core.signatures.value(op), b = original.signatures.value(op);
                require(core.commands.value(op) == original.commands.value(op) && a.args == b.args &&
                            a.result == b.result && a.english == b.english && a.defaults == b.defaults,
                        "网络组件 SDK 命令 " + Str::number(op));
            }
        }
    }

    auto project = Project::create("应用通讯");
    auto path = project.paths("窗口").first();
    auto form = json(project.files[path]);
    form["组件"] = List{Json{{"名称", "服务器1"}, {"类型", "服务器"}, {"可视", false}},
                        Json{{"名称", "客户1"}, {"类型", "客户"}, {"可视", false}},
                        Json{{"名称", "数据报1"}, {"类型", "数据报"}, {"可视", false}},
                        Json{{"名称", "数据报2"},
                             {"类型", "数据报"},
                             {"可视", false},
                             {"原格式", Json{{"类型号", 0x10024}, {"通用属性", true}, {"属性", List{}}}}}};
    project.files[path] = dump(form);
    // The 0x10024 generation used the same public name. Its type number must
    // survive export, while the editor and event binder see 数据报.
    auto roundtrip = decodeLegacy(encodeLegacy(project, {}), {});
    auto restored = json(roundtrip.files[roundtrip.paths("窗口").first()])["组件"].toArray();
    auto legacy = restored.last().toObject();
    require(legacy["类型"] == "数据报" && legacy["原格式"].toObject()["类型号"].toInt() == 0x10024,
            "旧版数据报保留类型号");
    // Port zero is assigned before any listener starts. All messages stay
    // between widgets owned by this test, with no reliance on system services.
    project.files[project.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 进入, 整数型
.程序集变量 离开, 整数型
.程序集变量 断开, 整数型
.程序集变量 地址, 文本型
.程序集变量 回送, 逻辑型
.程序集变量 应答, 字节集
.程序集变量 次数, 整数型
.程序集变量 数据, 字节集

.子程序 __启动窗口_创建完毕
.局部变量 端口号, 整数型
.局部变量 i, 整数型
.局部变量 正确, 逻辑型
.局部变量 单字节, 字节型
服务器1.端口 ＝ 0
数据报1.端口 ＝ 0
数据报2.端口 ＝ 0
端口号 ＝ 数据报2.端口
数据报2.端口 ＝ -1
调试输出 (服务器1.端口 ＞ 0, 数据报1.端口 ＞ 0, 数据报2.端口 ＞ 0, 端口号 ＝ 数据报2.端口, 数据报1.端口 ≠ 数据报2.端口)
调试输出 (客户1.发送数据 (“未连接”), 服务器1.发送数据 (“无此客户”, {1}, ), 服务器1.取回客户 () ＝ “”, 取字节集长度 (数据报1.取回数据 ()))
调试输出 (客户1.连接 (“127.0.0.1”, 服务器1.端口), 客户1.发送数据 ({0,1,255,0}))
.计次循环首 (1500, )
    处理事件 ()
    .如果真 (取字节集长度 (应答) ＞ 0)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
调试输出 (进入, 回送, 应答 ＝ {0,1,255,0}, 地址 ≠ “”, 服务器1.取回客户 () ＝ “”, 取字节集长度 (客户1.取回数据 ()))
服务器1.断开客户 (地址)
.计次循环首 (1500, )
    处理事件 ()
    .如果真 (离开 ＝ 1 且 断开 ＝ 1)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
调试输出 (离开, 断开, 服务器1.发送数据 (地址, “无连接”, 1), 客户1.发送数据 (“无连接”))
客户1.断开连接 ()
正确 ＝ 真
.计次循环首 (12, i)
    .如果真 (数据报1.发送数据 (, 数据报2.端口, i) ＝ 假)
        正确 ＝ 假
        跳出循环 ()
    .如果真结束
    .计次循环首 (1000, )
        处理事件 ()
        .如果真 (次数 ＝ i)
            跳出循环 ()
        .如果真结束
        延时 (1)
    .计次循环尾 ()
    .如果真 (数据 ≠ 到字节集 (i))
        正确 ＝ 假
        跳出循环 ()
    .如果真结束
.计次循环尾 ()
调试输出 (正确, 次数, 取字节集长度 (数据报2.取回数据 ()))
调试输出 (数据报1.发送数据 (“127.0.0.1”, 数据报2.端口, “消息”))
.计次循环首 (1000, )
    处理事件 ()
    .如果真 (次数 ＝ 13)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
调试输出 (数据 ＝ 到字节集 (“消息”))
单字节 ＝ 255
调试输出 (数据报1.发送数据 (, 数据报2.端口, 单字节))
.计次循环首 (1000, )
    处理事件 ()
    .如果真 (次数 ＝ 14)
        跳出循环 ()
    .如果真结束
    延时 (1)
.计次循环尾 ()
调试输出 (数据 ＝ {255})
结束 ()

.子程序 _服务器1_客户进入
地址 ＝ 服务器1.取回客户 ()
进入 ＝ 进入 ＋ 1

.子程序 _服务器1_数据到达
.如果真 (地址 ＝ 服务器1.取回客户 ())
    回送 ＝ 服务器1.发送数据 (地址, 服务器1.取回数据 (), 200)
.如果真结束

.子程序 _服务器1_客户离开
.如果真 (地址 ＝ 服务器1.取回客户 ())
    离开 ＝ 离开 ＋ 1
.如果真结束

.子程序 _客户1_数据到达
应答 ＝ 客户1.取回数据 ()

.子程序 _客户1_连接断开
断开 ＝ 断开 ＋ 1

.子程序 _数据报2_数据到达
次数 ＝ 次数 ＋ 1
数据 ＝ 数据报2.取回数据 ()
.如果真 (次数 ＝ 1)
    数据报2.端口 ＝ 0
.如果真结束
)ecc";
    expectProject(
        project,
        "真 真 真 真 真\n假 假 真 0\n真 真\n1 真 真 真 真 0\n1 1 假 假\n真 12 0\n真\n真\n真\n真\n");
}
} // namespace e::test
