#include "port_test.hpp"
#include "libs/advancedtabs_format.hpp"

namespace e::test {
namespace {
// The page table and outer control record have independent version numbers.
void checkTabRecords(const Project &source) {
    for (int version : {1, 2, 3}) {
        tabdata::Design design;
        design.version = version == 1 ? 2 : version == 2 ? 5 : 6;
        design.tail.resize(version == 1 ? 22 : version == 2 ? 24 : 25);
        design.pages.version = version;
        design.pages.items.resize(2);
        auto &a = design.pages.items[0];
        a.name = "alpha";
        a.state[0] = 5;
        a.state[20] = 113; // opaque field must survive an edited title
        if (version >= 2)
            a.tip = "help";
        if (version >= 3)
            a.extra = 29;
        design.pages.items[1].name = "beta";
        design.start[2] = 1;
        auto raw = design.bytes();
        tabdata::Design parsed;
        require(parsed.parse(raw) && parsed.bytes() == raw, "高级选择夹完整字段保留");
        tabdata::Pages table;
        auto packed = design.pages.bytes();
        for (int n = 0; n < packed.size(); ++n)
            require(!table.parse(packed.left(n)), "高级选择夹截断表应拒绝读取");
        auto p = source;
        p.files[p.paths("源码").first()] = ".版本 2\n.支持库 iext3\n.程序集 窗口程序集1\n"
                                           ".子程序 __启动窗口_创建完毕\n结束 ()\n";
        auto path = p.paths("窗口").first();
        auto form = json(p.files[path]);
        auto box = form["组件"].toArray().first().toObject();
        box["原格式"] = Json{{"通用属性", true}, {"属性", List{Str::fromLatin1(raw.toHex())}}};
        form["组件"] = List{box};
        p.files[path] = dump(form);
        auto encoded = encodeLegacy(p, {});
        auto restored = decodeLegacy(encoded, {});
        require(encodeLegacy(restored, {}) == encoded, "高级选择夹旧版窗口无损往返");
        path = restored.paths("窗口").first();
        form = json(restored.files[path]);
        box = form["组件"].toArray().first().toObject();
        require(box["页标题"].toArray() == List{"alpha", "beta"} && box["现行子夹"].toInt() == 1,
                "高级选择夹页标题及初始页");
        box["页标题"] = List{"alpha - new", "beta"};
        box["子夹头高度"] = 32;
        form["组件"] = List{box};
        restored.files[path] = dump(form);
        auto updated = decodeLegacy(encodeLegacy(restored, {}), {});
        box = json(updated.files[path])["组件"].toArray().first().toObject();
        auto hex = box["原格式"].toObject()["属性"].toArray().first().toString();
        a.name = "alpha - new";
        design.bar[0] = 32;
        require(Bytes::fromHex(hex.toLatin1()) == design.bytes(), "修改高级选择夹标题不改变其它字段");
    }
}
} // namespace
void advancedTabsTests() {
    auto lib = nativeLibrary("iext3");
    require(lib.widgetTypes.contains(2) && lib.types.value(1) == "高级选择夹" &&
                lib.events.value(2).size() == 5 && lib.props.value(2).size() == 63,
            "高级选择夹接口");
    auto p = Project::create("高级选择夹");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{Json{{"名称", "选择夹1"},
                             {"类型", "高级选择夹"},
                             {"左边", 10},
                             {"顶边", 8},
                             {"宽度", 340},
                             {"高度", 234}},
                        Json{{"名称", "标签1"},
                             {"类型", "标签"},
                             {"左边", 12},
                             {"顶边", 28},
                             {"宽度", 64},
                             {"高度", 18},
                             {"父组件", "选择夹1"},
                             {"所属子夹", 0}}};
    p.files[path] = dump(form);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.支持库 iext3
.程序集 窗口程序集1
.程序集变量 上次变更, 整数型
.程序集变量 允许切换, 逻辑型
.子程序 __启动窗口_创建完毕
.局部变量 甲, 整数型
.局部变量 乙, 整数型
.局部变量 丙, 整数型
.局部变量 丁, 整数型
调试输出 (选择夹1.取子夹数目 (), 选择夹1.现行子夹, 选择夹1.子夹头高度, 选择夹1.界面风格, 选择夹1.页面区左边, 选择夹1.页面区顶边)
调试输出 (选择夹1.删除子夹 (0), 选择夹1.隐藏子夹 (0))
调试输出 (选择夹1.加入子夹 (“工作页”, 8, 1, 2, 3))
调试输出 (选择夹1.取子夹图标 (1, 甲, 乙, 丙))
调试输出 (甲, 乙, 丙)
选择夹1.置子夹图标 (1, 7)
选择夹1.取子夹图标 (1, 甲, 乙, 丙)
调试输出 (甲, 乙, 丙)
选择夹1.置子夹数值 (1, 21, 22, 23)
选择夹1.取子夹数值 (1, 甲, , 丙)
调试输出 (甲, 丙)
选择夹1.置子夹头底色 (1, 33)
选择夹1.取子夹头底色 (1, 甲, 乙, 丙)
调试输出 (甲, 乙, 丙)
选择夹1.置子夹头底图 (, 7, 8)
选择夹1.取子夹头底图 (0, 甲, 乙, 丙)
调试输出 (甲, 乙, 丙, 选择夹1.取子夹图标 (99))
选择夹1.置子夹名称 (1, “页二”)
选择夹1.置子夹提示文本 (1, “页二说明”)
调试输出 (选择夹1.取子夹名称 (1), 选择夹1.取子夹提示文本 (1), 选择夹1.取子夹数目 ())
选择夹1.取子夹头区域 (0, 甲, 乙, 丙, 丁)
调试输出 (甲 ≥ 10, 乙 ≥ 8, 丙 ＞ 0, 丁 ＞ 0)
选择夹1.现行子夹 ＝ 1
调试输出 (选择夹1.现行子夹, 上次变更)
允许切换 ＝ 真
选择夹1.禁止子夹 (1)
选择夹1.现行子夹 ＝ 1
调试输出 (选择夹1.现行子夹, 上次变更, 选择夹1.子夹是否被禁止 ())
选择夹1.隐藏子夹 (1)
调试输出 (选择夹1.现行子夹, 选择夹1.子夹是否被隐藏 (1))
选择夹1.显示隐藏子夹 ＝ 真
选择夹1.现行子夹 ＝ 1
调试输出 (选择夹1.现行子夹, 选择夹1.删除子夹 (1))
选择夹1.表头方向 ＝ 2
选择夹1.允许多行表头 ＝ 假
选择夹1.子夹头高度 ＝ 24
选择夹1.竖排子夹名称 ＝ 真
选择夹1.正常标题颜色 ＝ 255
选择夹1.图标图片组 ＝ {1, 2, 3}
选择夹1.强制刷新 ()
调试输出 (选择夹1.取子夹数目 (), 选择夹1.页面区左边, 选择夹1.页面区顶边, 选择夹1.正常标题颜色, 选择夹1.允许多行表头, 选择夹1.竖排子夹名称, 取字节集长度 (选择夹1.图标图片组))
选择夹1.隐藏自身 ＝ 真
调试输出 (选择夹1.页面区宽度, 选择夹1.页面区高度, 标签1.宽度)
结束 ()

.子程序 _选择夹1_将改变子夹, 逻辑型
.参数 子夹索引, 整数型
返回 (允许切换)

.子程序 _选择夹1_子夹被改变
上次变更 ＝ 选择夹1.现行子夹
)ecc";
    checkTabRecords(p);
    expectProject(
        p, "1 0 20 1 1 23\n假 假\n1\n1\n1 2 3\n7 -1 -1\n21 23\n33 0 0\n7 8 -1 0\n"
           "页二 页二说明 2\n真 真 真 真\n0 0\n1 1 真\n0 真\n1 真\n1 27 1 255 假 真 3\n340 234 64\n");
}
} // namespace e::test
