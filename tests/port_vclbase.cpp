#include "port_test.hpp"

namespace e::test {
void vclbaseTests() {
    auto api = nativeLibrary("vclbase");
    require(api.widgetTypes.size() == 18 && api.signatures.size() == 35 && api.types.size() == 20 &&
                !api.widgetTypes.contains(1) && !api.widgetTypes.contains(13),
            "VCLBase 类型编号");
    const Str path = "installed/e/lib/vclbase.fne";
    if (QFileInfo::exists(path)) {
        auto sdk = Library::fromFile(path);
        require(api.guid == sdk.guid && api.types == sdk.types && api.props == sdk.props &&
                    api.events == sdk.events && api.members == sdk.members && api.commands == sdk.commands,
                "VCLBase 原版控件、属性和事件顺序");
        for (int op = 0; op < 35; ++op) {
            auto a = api.signatures.value(op), b = sdk.signatures.value(op);
            require(a.result == b.result && a.args == b.args && a.defaults == b.defaults &&
                        a.english == b.english,
                    "VCLBase 方法签名 " + sdk.commands.value(op));
        }
        for (auto id : api.widgetTypes) {
            for (auto key : sdk.eventSignatures.value(id).keys()) {
                auto a = api.eventSignature(id, key), b = sdk.eventSignature(id, key);
                require(a.result == b.result && a.args == b.args, "VCLBase 事件签名 " + key);
            }
        }
    }
    auto p = Project::create("VCLBase");
    const auto formPath = p.paths("窗口").first();
    auto form = json(p.files[formPath]);
    List controls;
    const QStringList names = {"",       "",           "容器",   "面板",   "网格",   "选项",   "选色",
                               "查找",   "带标",       "掩码框", "位图钮", "单选组", "键值表", "",
                               "快捷键", "图片框选择", "滚动区", "分隔线", "分割线", "单例",   "动画钮"};
    for (int id = 2; id < names.size(); ++id) {
        if (names.at(id).isEmpty())
            continue;
        Json item{{"名称", names.at(id)}, {"类型", api.types.at(id - 1)},
                  {"左边", id % 4 * 104}, {"顶边", id / 4 * 65},
                  {"宽度", 100},          {"高度", 60}};
        if (id == 9) {
            // V1 mask, edge bits, border, case, read-only, content, LOGFONT
            // and text colour. Keep the mask independent of property writes.
            Bytes raw = Bytes::fromHex("010000000c000000") + Bytes("####/##;1;_");
            raw[4] = char(raw.size() - 8);
            raw += Bytes::fromHex("050000ff0f05000000000000000000000000000000");
            raw += Bytes(60, 0) + Bytes::fromHex("080000ff");
            item["原格式"] = Json{{"通用属性", true}, {"属性", List{Str::fromLatin1(raw.toHex())}}};
        }
        controls.append(item);
    }
    form["组件"] = controls;
    p.files[formPath] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 vclbase
.程序集 窗口程序集1
.程序集变量 显示数, 整数型
.程序集变量 关闭数, 整数型
.程序集变量 选择数, 整数型
.子程序 __启动窗口_创建完毕
.局部变量 项目文本, 文本型
.局部变量 图, 整数型
.局部变量 选中图, 整数型
.局部变量 缩进, 整数型
.局部变量 数据, 整数型
.局部变量 左, 整数型
.局部变量 顶, 整数型
.局部变量 右, 整数型
.局部变量 底, 整数型
面板.设置提示 (“面板提示”)
调试输出 (网格.行数, 网格.列数, 网格.当前行, 网格.当前列, 网格.固定行数, 网格.固定列数)
调试输出 (网格.置单元格文本 (0, 0, “甲”), 网格.取单元格文本 (0, 0), 网格.置单元格附加数据 (2, 3, 999), 网格.取单元格附加数据 (2, 3))
调试输出 (网格.置单元格文本 (8, 3, “无效”), 网格.置单元格附加数据 (0, -1, 5))
网格.行数 ＝ 8
网格.列数 ＝ 9
网格.当前行 ＝ 4
网格.当前列 ＝ 5
网格.允许编辑 ＝ 真
调试输出 (网格.行数, 网格.列数, 网格.当前行, 网格.当前列, 网格.当前单元格可否编辑, 网格.取单元格附加数据 (2, 3))
调试输出 (选项.加入项目 (“甲”), 选项.取项目 (0, 项目文本, 图, 选中图, 缩进, 数据), 项目文本, 图, 选中图, 缩进, 数据)
调试输出 (选项.加入项目 (“乙”, 3, 4, 2, 800), 选项.修改项目 (1, “丙”, , , , 900), 选项.取项目数 ())
调试输出 (选项.取项目 (1, 项目文本, 图, 选中图, 缩进, 数据), 项目文本, 图, 选中图, 缩进, 数据)
项目文本 ＝ “保持”
数据 ＝ 0
调试输出 (选项.取项目 (1, , , , , 数据), 数据, 选项.取项目 (99, 项目文本), 项目文本)
选项.现行选中项 ＝ 1
调试输出 (选项.内容, 选项.现行选中项)
调试输出 (键值表.行数, 键值表.列数, 键值表.当前行, 键值表.当前列, 键值表.插入行 (“k”, “v”, 真))
调试输出 (键值表.查找行 (“k”), 键值表.查找行 (“x”), 键值表.取值 (“k”), 键值表.置值 (“k”, “新值”), 键值表.取值 (“k”))
调试输出 (键值表.置文本 (1, 1, “数据”), 键值表.取文本 (1, 1), 键值表.取值 (“k”))
调试输出 (键值表.置类型 (1, 2), 键值表.取类型 (1), 键值表.置下拉列表文本 (1, “一”), 键值表.取下拉列表文本 (1), 键值表.有下拉列表 (1))
调试输出 (键值表.置只读 (1, 真), 键值表.取只读 (1), 键值表.置掩码 (1, “LL99”), 键值表.取掩码 (1))
调试输出 (键值表.置键名称 (1, “新键”), 键值表.取键名称 (1), 键值表.置最大输入长度 (1, 14), 键值表.取最大输入长度 (1))
调试输出 (键值表.插入行 (“键二”, “值二”, 真), 键值表.置选择区 (0, 1, 1, 2), 键值表.取选择区 (左, 顶, 右, 底), 左, 顶, 右, 底)
调试输出 (键值表.删除行 (1), 键值表.查找行 (“键二”), 键值表.取值 (“键二”), 键值表.查找行 (“新键”))
查找.寻找文本 ＝ “模式”
查找.区分大小写 ＝ 真
调试输出 (查找.打开 (), 查找.寻找文本, 查找.区分大小写)
查找.关闭 ()
调试输出 (显示数, 关闭数)
带标.标题内容 ＝ “标题”
带标.内容 ＝ “内容”
掩码框.内容 ＝ “202601”
调试输出 (带标.标题内容, 带标.内容, 掩码框.掩码, 掩码框.内容)
单选组.单选项 ＝ “苹果” ＋ #换行符 ＋ “香蕉”
单选组.现行选中项 ＝ 1
调试输出 (单选组.现行选中项, 选择数)
位图钮.标题 ＝ “确定”
动画钮.标题 ＝ “播放”
动画钮.图片1 ＝ {71,73,70,56,57,97,1,0,1,0,128,0,0,0,0,0,255,255,255,44,0,0,0,0,1,0,1,0,0,2,1,76,0,59}
调试输出 (位图钮.标题, 动画钮.标题, 取字节集长度 (动画钮.图片1))
快捷键.键 ＝ 65
快捷键.功能键 ＝ 2
选色.颜色 ＝ 255
图片框选择.过滤器 ＝ “图片|*.png”
滚动区.横向滚动条尺寸 ＝ 400
滚动区.横向滚动条位置 ＝ 12
调试输出 (快捷键.键, 快捷键.功能键, 选色.颜色, 图片框选择.过滤器, 滚动区.横向滚动条位置)
结束 ()
.子程序 _网格_单元格被选择, 逻辑型
.参数 行, 整数型
.参数 列, 整数型
返回 (真)
.子程序 _单选组_选中项被改变
选择数 ＝ 选择数 ＋ 1
.子程序 _查找_被显示
显示数 ＝ 显示数 ＋ 1
.子程序 _查找_被关闭
关闭数 ＝ 关闭数 ＋ 1
.子程序 _键值表_取文本, 文本型
.参数 行, 整数型
.参数 列, 整数型
返回 (“显示” ＋ 到文本 (行) ＋ 到文本 (列))
)ecc";
    expectProject(p, "5 5 1 1 1 1\n真 甲 真 999\n假 假\n8 9 4 5 真 999\n"
                     "真 真 甲 -1 -1 0 0\n真 真 2\n真 丙 3 4 2 900\n真 900 假 保持\n丙 1\n"
                     "2 2 1 1 1\n1 -1 v 真 新值\n真 显示11 数据\n真 2 真 一 真\n真 真 真 LL99\n"
                     "真 新键 真 14\n2 真 真 0 1 1 2\n真 1 值二 -1\n真 模式 真\n1 1\n"
                     "标题 内容 ####/##;1;_ 2026-01\n1 1\n确定 播放 34\n65 2 255 图片|*.png 12\n");
}
} // namespace e::test
