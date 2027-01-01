#include "port_test.hpp"

namespace e::test {
void oaTests() {
    auto api = nativeLibrary("eOALib");
    require(api.widgetTypes.contains(1) && api.nativeTypes.size() == 5 && api.nativeRecords.contains(7) &&
                api.events.value(1).size() == 16 && api.extensionCommands.contains("对象接口.插入表格"),
            "办公组件接口");
    require(!api.sourceProject.isEmpty() && api.implementations.size() == 206 &&
                api.nativeSymbols.size() == 206 && api.nativeWidgetCommands.size() == 73 &&
                api.recordDefinitions.contains(7) && api.extensionCommands.contains("办公组件.取错误信息"),
            "办公组件的源码、控件和扩展命令");
    const Str file = "installed/e/lib/eOALib.fne";
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(api.types == sdk.types && api.enums == sdk.enums && api.enumOrder == sdk.enumOrder &&
                    api.typeEnglish == sdk.typeEnglish && api.events == sdk.events,
                "办公组件 SDK 类型、事件与枚举");
        auto members = sdk.members;
        members[1].append(285);
        members[4].append(286);
        require(api.members == members && api.group.mid(0, sdk.commands.size()) == sdk.group &&
                    api.memberEnglish == sdk.memberEnglish,
                "办公组件的共享方法、原版顺序和英文名");
        for (int type = 1; type <= 7; ++type)
            require(api.props.value(type) == sdk.props.value(type) &&
                        api.propTypes.value(type) == sdk.propTypes.value(type),
                    "办公组件属性与原版一致 " + Str::number(type));
        for (int op = 0; op < sdk.commands.size(); ++op) {
            auto sig = api.signatures.value(op), original = sdk.signatures.value(op);
            require(api.commands.value(op) == sdk.commands.value(op) && sig.args == original.args &&
                        sig.result == original.result && sig.english == original.english &&
                        sig.defaults == original.defaults,
                    "办公组件 SDK 原型 " + Str::number(op) + " " + sdk.commands.value(op));
        }
    }
    auto p = Project::create("办公组件");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "办公组件1"},
                             {"类型", "办公组件"},
                             {"左边", 0},
                             {"顶边", 0},
                             {"宽度", 450},
                             {"高度", 280}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 eOALib
.程序集 窗口程序集1
.程序集变量 打开次数, 整数型
.程序集变量 保存次数, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 页面, 页面接口
.局部变量 工作页, 工作表接口
.局部变量 对象集, 对象接口
.局部变量 单元, 表格接口
.局部变量 记录, 修订接口
.局部变量 页边距, 页面边距
.局部变量 纸宽, 整数型
.局部变量 纸高, 整数型
.局部变量 内容, 字节集
.局部变量 字体列表, 文本型, , "0"
调试输出 (页面.是否为空 (), 工作页.是否为空 (), 对象集.是否为空 (), 单元.是否为空 (), 记录.是否为空 ())
页面 ＝ 办公组件1.取页面接口 ()
工作页 ＝ 办公组件1.取工作表接口 ()
对象集 ＝ 办公组件1.取对象接口 ()
单元 ＝ 办公组件1.取表格接口 ()
记录 ＝ 办公组件1.取修订接口 ()
调试输出 (页面.是否为空 (), 工作页.取个数 (), 工作页.取当前 (), 工作页.取索引 (“工作表1”))
页面.取大小 (纸宽, 纸高)
页边距 ＝ 页面.取边距 ()
调试输出 (纸宽, 纸高, 页面.取方向 (), 页边距.左边距, 页边距.上边距, 页边距.右边距, 页边距.下边距)
页面.置大小 (, 2800)
页面.取大小 (纸宽, 纸高)
调试输出 (纸宽, 纸高)
页面.置大小 (-1, 9)
页边距.左边距 ＝ 150
页边距.上边距 ＝ 160
页边距.右边距 ＝ 170
页边距.下边距 ＝ 180
页面.置边距 (页边距)
页边距.左边距 ＝ 2100
页面.置边距 (页边距)
页边距 ＝ 页面.取边距 ()
调试输出 (页边距.左边距, 页边距.上边距, 页边距.右边距, 页边距.下边距)
页面.置页眉 (“临时”)
页面.置页眉 ()
调试输出 (页面.取页眉 () ＝ “”)
页面.置页眉 (“页眉”, 1)
页面.置页脚 (“页脚”, 1)
调试输出 (页边距.左边距, 页面.取页眉 (), 页面.取页脚 ())
页面.添加页 ()
调试输出 (页面.取页数 (), 页面.可否删除当前页 ())
页面.删除尾空页 ()
办公组件1.置显示比例 (130)
办公组件1.插入文本 (, 1, “甲乙丙”)
记录.置修订状态 (真)
办公组件1.插入文本 (, 1, “补充”)
调试输出 (记录.取修订状态 (), 工作页.取文本 (), 工作页.取字符数 (), 办公组件1.取显示比例 ())
记录.拒绝所有 ()
调试输出 (工作页.取文本 (), 办公组件1.是否已修改 (), 办公组件1.保存文件 (“正文.docx”))
办公组件1.新建文件 ()
调试输出 (办公组件1.打开文件 (“正文.docx”, , 假, 假), 工作页.取文本 (), 页面.取页眉 (), 打开次数, 保存次数)
字体列表 ＝ 办公组件1.取可用字体 ()
调试输出 (取数组成员数 (字体列表) ＞ 0, 工作页.插入 (1, “第一页”), 工作页.取名称 (2))
对象集.画矩形 (100, 200, 650, 850)
对象集.取大小 (对象集.取当前名称 (), 纸宽, 纸高)
调试输出 (纸宽, 纸高, 对象集.取所在页 (对象集.取当前名称 ()))
对象集.置大小 (对象集.取当前名称 (), , 700)
对象集.取大小 (对象集.取当前名称 (), 纸宽, 纸高)
调试输出 (纸宽, 纸高)
写到文件 (“数据.csv”, 到字节集 (“name,qty” ＋ #换行符 ＋ “A,42”))
调试输出 (办公组件1.打开文件 (“数据.csv”, , 假, 假), 单元.是否为表格 (), 对象集.取当前名称 ())
调试输出 (单元.取行数 (“Tab1”), 单元.取列数 (“Tab1”), 单元.置单元格别名 (“Tab1”, 2, 2, “数量”))
调试输出 (单元.取所在表格 (“数量”), 单元.取所在行 (“数量”), 单元.取所在列 (“数量”), 单元.取单元格数值 (“数量”))
单元.置单元格数值 (“数量”, 12.5)
调试输出 (单元.取表格单元格文本 (“Tab1”, 2, 2), 单元.置单元格批注 (“数量”, “测试”), 单元.取单元格批注 (“数量”))
单元.置光标位置 (“Tab1”, 1, 1)
单元.插入行 (2)
调试输出 (单元.取所在行 (“数量”), 单元.取行数 (“Tab1”), 办公组件1.保存文件 (“数据.xlsx”))
调试输出 (办公组件1.打开文件 (“数据.xlsx”, , 假, 假), 单元.取表格单元格文本 (“Tab1”, 3, 2))
内容 ＝ 办公组件1.取文件内容 ()
办公组件1.新建文件 ()
调试输出 (取字节集长度 (内容) ＞ 0, 办公组件1.置文件内容 (内容) ≠ “”, 单元.取表格单元格文本 (“Tab1”, 3, 2))
调试输出 (办公组件1.保存文件 (“不支持.ewd”), 办公组件1.打开文件 (“不支持.ost”, , 假, 假), 单元.取行数 (“Tab1”))
结束 ()
.子程序 _办公组件1_打开文件完毕
打开次数 ＝ 打开次数 ＋ 1
.子程序 _办公组件1_保存文件完毕
保存次数 ＝ 保存次数 ＋ 1
)ecc";
    expectProject(p, "真 真 真 真 真\n假 1 工作表1 1\n2100 2970 真 200 200 200 200\n"
                     "2100 2800\n150 160 170 180\n真\n150 页眉 页脚\n2 真\n"
                     "真 甲乙丙补充 5 130\n甲乙丙 真 真\n真 甲乙丙 页眉 1 1\n真 真 工作表1\n"
                     "550 650 1\n550 700\n真 真 Tab1\n2 2 真\nTab1 2 2 42\n12.5 真 测试\n3 3 真\n"
                     "真 12.5\n真 真 12.5\n假 假 3\n");
    source = R"ecc(.版本 2
.支持库 eOALib
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 图元, 对象接口
.局部变量 表格, 表格接口
图元 ＝ 办公组件1.取对象接口 ()
表格 ＝ 办公组件1.取表格接口 ()
调试输出 (图元.插入表格 (5, 6, ), 表格.取列数 (“Tab1”), 表格.取行数 (“Tab1”))
表格.置表格单元格文本 (“Tab1”, 3, 2, “内容”)
调试输出 (表格.取表格单元格文本 (“Tab1”, 3, 2), 办公组件1.保存文件 (“旧文档.ewd”), 办公组件1.取错误信息 () ≠ “”)
结束 ()
)ecc";
    expectNative(p, "真 6 5\n内容 假 真\n");
    bool extension = false;
    try {
        encodeLegacy(p, {});
    } catch (const Error &err) {
        extension = err.message.contains("扩展命令");
    }
    require(extension, "办公组件扩展命令不能用原版编号导出");
}
} // namespace e::test
