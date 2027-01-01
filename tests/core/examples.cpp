#include "fixtures.hpp"
#include "suite.hpp"
#include <QFile>

namespace e::tests {
namespace {
void testExamples() {
    auto p = Project::read("examples/窗口问候/窗口问候.eproj");
    auto raw = encodeLegacy(p, libraryPath());
    auto q = decodeLegacy(raw, libraryPath());
    test(q.paths("源码").size() == 2 && q.paths("窗口").size() == 1, "多文件工程");
    test(encodeLegacy(q, {}) == raw, "新建工程离线往返");
    test(run(q, {"--ecc-test", "--set=编辑框1.内容= 小易 ", "--click=按钮1", "--read=标签1.标题",
                 "--set=编辑框1.内容=", "--click=按钮1", "--read=标签1.标题"}) ==
             "你好，小易！\n你好，朋友！\n",
         "跨程序集按钮事件");
    auto list = windowWithControls("项目操作");
    auto window = list.paths("窗口").first();
    auto form = json(list.files[window]);
    auto items = form["组件"].toArray();
    for (auto kind : QStringList{"组合框", "列表框", "选择列表框"})
        items.append(Json{{"类型", kind},
                          {"名称", kind + "1"},
                          {"宽度", 100},
                          {"高度", 75},
                          {"列表项目", List{"苹果", "梨子", "西瓜"}},
                          {"项目数值", List{47, -23, 88}},
                          {"字体数据", Str("f0ffffff") + Str(112, '0')}});
    form["组件"] = items;
    list.files[window] = dump(form);
    list.files[list.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 序号, 整数型
序号 ＝ 列表框1.加入项目 (“易语言”, 35)
选择列表框1.选中项目 (1, 真)
标签1.标题 ＝ 组合框1.取项目文本 (1) ＋ “/” ＋ 到文本 (列表框1.取项目数 ()) ＋ “/” ＋ 列表框1.取项目文本 (序号) ＋ “/” ＋ 到文本 (列表框1.取项目数值 (序号)) ＋ “/” ＋ 到文本 (选择列表框1.是否被选中 (1))
)ecc";
    auto sample = encodeLegacy(list, {});
    auto decoded = decodeLegacy(sample, {});
    auto widgets = json(decoded.files.value(decoded.paths("窗口").first()))["组件"].toArray();
    for (auto widget : widgets) {
        auto item = widget.toObject();
        auto kind = item["类型"].toString();
        if (kind != "组合框" && kind != "列表框" && kind != "选择列表框")
            continue;
        test(item["字体数据"].toString().startsWith("f0ffffff") &&
                 item["项目数值"].toArray() == List{47, -23, 88},
             "列表字体与项目数值 " + kind);
    }
    test(encodeLegacy(decoded, {}) == sample &&
             run(decoded, {"--ecc-test", "--item=组合框1,2", "--click=按钮1", "--read=标签1.标题"}) ==
                 "西瓜\n梨子/4/易语言/35/真\n",
         "原版列表和组合框");
    auto files = windowWithControls("文件选择");
    auto path = files.paths("窗口").first();
    auto shell = json(files.files[path]);
    auto data = shell["组件"].toArray();
    auto choices =
        QJsonDocument::fromJson(
            R"json([{"名称":"对话框1","类型":"通用对话框","类型值":1,"标题":"存储","文件名":"无标题","过滤器":"文本|*.txt|字节集|*.bin","初始过滤器":1,"初始目录":"","默认文件后缀":"txt","文件必须存在":false,"不改变目录":true,"左边":40,"顶边":90,"宽度":36,"高度":36},
{"名称":"文件框1","类型":"文件框","通配符":"*.eproj;*.ecc","允许选择多项":true,"左边":300,"顶边":87,"宽度":200,"高度":160},
{"名称":"目录框1","类型":"目录框","左边":52,"顶边":120,"宽度":190,"高度":130},
{"名称":"驱动器框1","类型":"驱动器框","左边":52,"顶边":86,"宽度":190,"高度":26}])json")
            .array();
    for (auto option : choices)
        data.append(option);
    shell["组件"] = data;
    files.files[path] = dump(shell);
    files.files[files.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
标签1.标题 ＝ 到文本 (对话框1.类型) ＋ “/” ＋ 对话框1.标题 ＋ “/” ＋ 对话框1.文件名 ＋ “/” ＋ 到文本 (对话框1.初始过滤器) ＋ “/” ＋ 对话框1.默认文件后缀 ＋ “/” ＋ 到文本 (对话框1.文件必须存在) ＋ “/” ＋ 到文本 (对话框1.不改变目录) ＋ “/” ＋ 文件框1.通配符 ＋ “/” ＋ 到文本 (文件框1.允许选择多项)
.如果真 (对话框1.打开 ())
    标签1.标题 ＝ 对话框1.文件名
.如果真结束
.子程序 _目录框1_目录被改变
文件框1.目录 ＝ 目录框1.目录
.子程序 _文件框1_选择文件被改变
标签1.标题 ＝ 文件框1.被选择文件
)ecc";
    auto saved = encodeLegacy(files, {});
    auto controls = decodeLegacy(saved, {});
    test(encodeLegacy(controls, {}) == saved, "文件框和通用对话框属性往返");
    test(run(controls,
             {"--ecc-test", "--click=按钮1", "--read=标签1.标题", "--set=目录框1.目录=examples/通讯录",
              "--set=文件框1.被选择文件=通讯录.eproj", "--read=标签1.标题"}) ==
             "1/存储/无标题/1/txt/假/真/*.eproj;*.ecc/真\n通讯录.eproj\n",
         "文件选择及事件、取消对话框");
    auto pick = run(controls, {"--ecc-test", "--file=文本示例", "--click=按钮1", "--read=标签1.标题"});
    test(QDir::fromNativeSeparators(pick).endsWith("/文本示例.txt\n"), "默认后缀与完整文件名");
    auto many = windowWithControls("文件多选");
    many.files[many.paths("源码").first()] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 选择, 文本型, , "0"
选择 ＝ 多文件对话框 (“选取文档”, “源文件|*.ecc;*.cpp|文档|*.md;*.txt|所有文件|*.*”, 1, “.”, 真, _启动窗口)
调试输出 (取数组成员数 (选择))
.如果真 (取数组成员数 (选择) ＝ 2)
    调试输出 (选择 [1], 选择 [2])
.如果真结束
选择 ＝ 多文件对话框 (, , , , , -1)
调试输出 (取数组成员数 (选择))
)ecc";
    auto wire = encodeLegacy(many, {});
    many = decodeLegacy(wire, {});
    test(encodeLegacy(many, {}) == wire, "多文件对话框选择窗口参数往返");
    QStringList openFiles{"--ecc-test", "--click=按钮1"};
    auto paths = run(many, openFiles + QStringList{"--file=README.md", "--file=CMakeLists.txt"});
    test(QDir::fromNativeSeparators(paths) == "2\n" + QFileInfo("README.md").absoluteFilePath() + " " +
                                                  QFileInfo("CMakeLists.txt").absoluteFilePath() + "\n0\n",
         "多选应保持顺序、完整路径且拒绝无效父窗口 " + paths);
    test(run(many, openFiles) == "0\n0\n" &&
             run(many, openFiles + QStringList{"--file=README.md", "--file=."}) == "0\n0\n",
         "取消或无效文件返回空数组");
    test(Dependencies::inspect(console("调试输出 (取字节集长度 (快照 ()))"))
                 .summary()
                 .contains("快照仅绘制") &&
             !Dependencies::inspect(console("调试输出 (“快照”)")).summary().contains("快照仅绘制"),
         "只对实际使用快照的工程说明窗口范围");
    test(
        run(console(
                ".局部变量 选择, 文本型, , \"0\"\n选择 ＝ 多文件对话框 ()\n调试输出 (取数组成员数 (选择), 取字节集长度 (快照 ()))"),
            {"--ecc-test", "--file=README.md"}) == "1 0\n",
        "无窗口的程序也可选取文件，快照为空");
    auto contacts = Project::read("examples/通讯录/通讯录.eproj");
    auto book = encodeLegacy(contacts, {});
    auto reopened = decodeLegacy(book, {});
    test(encodeLegacy(reopened, {}) == book, "多窗口工程及菜单的标识往返");
    auto pages = reopened.paths("窗口");
    test(pages.size() == 2 &&
             json(reopened.files[pages.first()])["编号"] != json(reopened.files[pages.last()])["编号"],
         "各窗口的窗体标识互不冲突");
    QStringList actions{"--ecc-test",
                        "--read=统计标签.标题",
                        "--set=分组树.现行选中项=2",
                        "--read=统计标签.标题",
                        "--exists=名片窗口",
                        "--menu=查看菜单",
                        "--read=名片窗口.名片内容.标题",
                        "--set=名片窗口.备注框.内容=测试",
                        "--click=名片窗口.关闭按钮",
                        "--exists=名片窗口",
                        "--click=全部按钮",
                        "--set=联系人列表.现行选中项=1",
                        "--click=查看按钮",
                        "--read=名片窗口.名片内容.标题",
                        "--read=名片窗口.备注框.内容",
                        "--menu=退出菜单",
                        "--exists=名片窗口"};
    for (auto &project : {contacts, reopened})
        test(
            run(project, actions) ==
                "共 3 位联系人\n共 1 位联系人\n假\n吴悦  设计组\n分机  6201\n假\n方宁  开发组\n分机  6102\n临时备注\n假\n",
            "菜单、跨窗口引用、关闭重载及父窗口销毁");
    auto sum = Project::read("examples/循环求和/循环求和.eproj");
    test(run(sum) == "合计为 28\n", "多文件控制台程序");
    auto module = Project::create("模块", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] =
        ".版本 2\n.程序集 计算\n.子程序 求平方, 整数型, 公开\n.参数 n, 整数型\n返回 (n × n)\n";
    auto b = encodeLegacy(module, libraryPath());
    auto imported = decodeLegacy(b, libraryPath());
    test(imported.index["类型"] == "易模块" && encodeLegacy(imported, {}) == b, "新建易模块往返");
    test(!compile(imported, Output::IR).contains("@main("), "易模块不含入口");
    test(compile(imported, Output::Object).size() > 64, "易模块目标文件");
}

void testFiles() {
    auto p = Project::create("内存文件", false);
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 文件测试
.子程序 _启动子程序, 整数型
.局部变量 文件, 整数型
.局部变量 数, 整数型
.局部变量 中文, 文本型
.局部变量 逻辑, 逻辑型
.局部变量 日期, 日期时间型
.局部变量 资料, 字节集
.局部变量 顺序, 整数型, , "2,3"
.局部变量 结果, 整数型, , "2,3"
文件 ＝ 打开内存文件 ()
顺序 [2] [3] ＝ 12
调试输出 (写出数据 (文件, 12345, “易语言”, 真, [2015年10月23日], 取字节集左边 (到字节集 (197121), 3)))
调试输出 (取读写位置 (文件), 取文件长度 (文件))
移到文件首 (文件)
资料 ＝ 读入字节集 (文件, 256)
调试输出 (资料 ＝ #对照数据)
移到文件首 (文件)
调试输出 (读入数据 (文件, 数, 中文, 逻辑, 日期, 资料))
调试输出 (数, 中文, 逻辑, 日期, 取字节集长度 (资料), 是否在文件尾 (文件))
移到文件首 (文件)
调试输出 (写出数据 (文件, 顺序), 取读写位置 (文件))
移到文件首 (文件)
调试输出 (读入数据 (文件, 结果), 结果 [2] [3])
关闭文件 (文件)
文件 ＝ 打开内存文件 ()
写文本行 (文件, “你好”, “世界”, 42, 真)
移到文件首 (文件)
调试输出 (读入一行 (文件), 取读写位置 (文件), 读入一行 (文件), 读入一行 (文件), 读入一行 (文件))
调试输出 (是否在文件尾 (文件), 移动读写位置 (文件, #文件尾, -4), 读入文本 (文件, 2))
关闭所有文件 ()
返回 (0)
.图片 对照数据, “资源/格式.bin”
)ecc";
    // Same typeless byte sequence as the original SDK, including GBK text,
    // one NUL terminator, a 32-bit boolean and length-prefixed binary data.
    p.add("资源", "资源/格式.bin",
          Bytes::fromHex("39300000D2D7D3EFD1D400010000000000000080A7E44003000000010203"));
    auto memory = run(p);
    test(
        memory ==
            "真\n30 30\n真\n真\n12345 易语言 真 2015年10月23日 3 真\n真 24\n真 12\n你好 6 世界 42 真\n真 真 真\n",
        "内存文件格式 " + memory);
    auto edit = Project::create("插入与删除", false);
    edit.files[edit.paths("源码").first()] = R"ecc(.版本 2
.程序集 文件
.子程序 _启动子程序, 整数型
.局部变量 路径, 文本型
.局部变量 号, 整数型
路径 ＝ 取运行目录 () ＋ “\编辑测试.txt”
修改 (打开内存文件 ())
修改 (打开文件 (路径, #改读, ))
号 ＝ 打开文件 (路径, #读入, )
调试输出 (插入文本 (号, “禁止写入”), 删除数据 (号, 1), 读入文本 (号, 3))
关闭文件 (号)
返回 (0)
.子程序 修改
.参数 号, 整数型
写出文本 (号, “abcd”)
移动读写位置 (号, #文件首, 2)
调试输出 (插入文本 (号, “甲”, 1), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (读入文本 (号, 7))
移到文件首 (号)
调试输出 (插入字节集 (号, {65}, {66}), 取读写位置 (号), 取文件长度 (号))
调试输出 (删除数据 (号, 2), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (插入文本行 (号, “abc”, “xyz”), 取读写位置 (号), 取文件长度 (号))
移到文件首 (号)
调试输出 (读入一行 (号), 读入一行 (号), 读入一行 (号))
移动读写位置 (号, #文件首, 3)
调试输出 (删除数据 (号, 0), 取读写位置 (号), 删除数据 (号, -1), 取读写位置 (号), 取文件长度 (号))
调试输出 (删除数据 (号, 200), 取文件长度 (号), 删除数据 (号, 1))
关闭文件 (号)
)ecc";
    auto actual = run(edit);
    const Str changes =
        "真 5 7\nab甲1cd\n真 2 9\n真 7 7\n真 10 17\nabc xyz AB甲1cd\n真 3 真 3 17\n真 3 真\n";
    test(actual == changes + changes + "假 假 abc\n", "文件插入、删除后的位置和兼容文本字节数 " + actual);
    auto disk = Project::create("磁盘文件", false);
    disk.files[disk.paths("源码").first()] = R"ecc(.版本 2
.程序集 磁盘测试
.子程序 _启动子程序, 整数型
.局部变量 路径, 文本型
.局部变量 号, 整数型
.局部变量 新, 文本型
路径 ＝ 取运行目录 () ＋ “\数据”
调试输出 (创建目录 (路径), 文件是否存在 (路径))
新 ＝ 路径 ＋ “\中文.txt”
号 ＝ 打开文件 (新, #改读, #禁止读写)
调试输出 (号 ＞ 0, 打开文件 (新, #读入, ) ＝ 0)
调试输出 (写出文本 (号, “中文”), 写文本行 (号, 123), 取读写位置 (号), 取文件长度 (号))
调试输出 (移到文件首 (号), 读入一行 (号), 是否在文件尾 (号))
关闭文件 (号)
调试输出 (文件是否存在 (新), 取文件尺寸 (新), 位与 (取文件属性 (路径), #子目录))
调试输出 (复制文件 (新, 路径 ＋ “\二.txt”), 文件更名 (路径 ＋ “\二.txt”, 路径 ＋ “\备份.bak”))
调试输出 (寻找文件 (路径 ＋ “\*.txt”, ))
调试输出 (递归 (路径))
调试输出 (寻找文件 (路径 ＋ “\*.bak”, ))
调试输出 (删除文件 (新), 删除目录 (路径), 文件是否存在 (新))
返回 (0)
.子程序 递归, 整数型
.参数 路径, 文本型
.局部变量 项, 文本型
.局部变量 次数, 整数型
项 ＝ 寻找文件 (路径 ＋ “\*.*”, )
.判断循环首 (项 ≠ “”)
次数 ＝ 次数 ＋ 1
.如果真 (文件是否存在 (路径 ＋ “\子”) ＝ 假)
创建目录 (路径 ＋ “\子”)
结果 (路径 ＋ “\子”)
.如果真结束
项 ＝ 寻找文件 (, )
.判断循环尾 ()
返回 (次数)
.子程序 结果
.参数 路径, 文本型
寻找文件 (路径 ＋ “\*”, )
)ecc";
    auto result = run(disk);
    test(result ==
             "真 真\n真 真\n真 真 9 9\n真 中文123 真\n真 9 16\n真 真\n中文.txt\n2\n备份.bak\n真 真 假\n",
         "磁盘文件和递归查找 " + result);
}

void testEventTransfer() {
    auto p = windowWithControls("事件转移");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    auto controls = form["组件"].toArray();
    auto first = controls[0].toObject();
    first["标题"] = "测试";
    controls[0] = first;
    for (
        auto item :
        QJsonDocument::fromJson(
            R"json([{"类型":"按钮","名称":"普通","标题":"原始","左边":180,"顶边":60,"宽度":90,"高度":30,"标记":"33"},{"类型":"按钮","名称":"第二个","标题":"按钮2","左边":180,"顶边":100,"宽度":90,"高度":30,"标记":"22"},{"类型":"标签","名称":"标签2","标题":"","左边":20,"顶边":165,"宽度":520,"高度":38}])json")
            .array())
        controls << item;
    form["组件"] = controls;
    p.files[path] = dump(form);
    auto unit = p.paths("源码").first();
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 副本, 按钮
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 结果, 逻辑型
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
轨迹 ＝ “”
普通.标题 ＝ “运行时”
普通.标记 ＝ “88”
结果 ＝ 复制窗口组件 (普通, 副本)
标签1.标题 ＝ 到文本 (结果) ＋ “/” ＋ 副本.标题 ＋ “/” ＋ 到文本 (副本.可视) ＋ “/” ＋ 副本.标记 ＋ “/” ＋ 到文本 (副本.顶边)
副本.标记 ＝ “7”
副本.可视 ＝ 真
副本.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 到文本 (事件转移 (第二个, 普通))
第二个.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 到文本 (事件转移 (第二个, ))
第二个.发送信息 (245, 0, 0)
副本.销毁 (真)
标签2.标题 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (副本)) ＋ “/” ＋ 当前.标题
.子程序 _普通_被单击
.局部变量 按钮, 按钮
按钮 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ “A” ＋ 按钮.标记
.子程序 _第二个_被单击
.局部变量 按钮, 按钮
按钮 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ “B” ＋ 按钮.标记
)ecc";
    auto execute = [&](QStringList extra) {
        auto encoded = encodeLegacy(p, {});
        auto legacy = decodeLegacy(encoded, {});
        test(encodeLegacy(legacy, {}) == encoded, "动态组件往返");
        return run(legacy, QStringList{"--ecc-test", "--click=按钮1", "--read=标签1.标题"} + extra);
    };
    // Captured on the original Windows IDE with this same .e project.
    auto result = execute({"--read=标签2.标题"});
    test(result == "真/原始/假/33/60\nA7真A22真B22/假/测试\n", "复制组件与转移及取消 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 永久, 按钮
.程序集变量 临时, 按钮
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 结果, 逻辑型
.局部变量 来源, 按钮
来源 ＝ 取事件组件 ()
结果 ＝ 复制窗口组件 (试验窗口.原键, 永久)
轨迹 ＝ 到文本 (结果) ＋ 到文本 (是否已创建 (永久))
载入 (试验窗口, _启动窗口, 假)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 永久.标题
复制窗口组件 (试验窗口.原键, 临时)
永久.标题 ＝ “永久”
临时.标题 ＝ “临时”
永久.发送信息 (245, 0, 0)
临时.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ “/” ＋ 试验窗口.标题
试验窗口.销毁 (真)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 到文本 (是否已创建 (临时))
载入 (试验窗口, _启动窗口, 假)
轨迹 ＝ 轨迹 ＋ “/” ＋ 到文本 (是否已创建 (永久)) ＋ 到文本 (是否已创建 (临时)) ＋ 永久.标题
试验窗口.销毁 (真)
标签1.标题 ＝ 轨迹 ＋ “/” ＋ 来源.标题
)ecc";
    p.add(
        "窗口", "窗口/试验窗口.efrm",
        R"json({"名称":"试验窗口","程序集":"试验窗口程序集","宽度":310,"高度":180,"标题":"试验","组件":[{"名称":"原键","类型":"按钮","标题":"初始","左边":12,"顶边":16,"宽度":85,"高度":30}]})json");
    p.add("源码", "源码/试验窗口.ecc", R"ecc(.版本 2
.程序集 试验窗口程序集
.子程序 _原键_被单击
.局部变量 来源, 按钮
来源 ＝ 取事件组件 ()
试验窗口.标题 ＝ 试验窗口.标题 ＋ 来源.标题
)ecc");
    result = execute({});
    test(result == "真假/真初始/试验永久临时/假假/真假初始/测试\n",
         "窗口载入前复制、载入后复制和重开 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.程序集变量 轨迹, 文本型
.子程序 _按钮1_被单击
.局部变量 当前, 按钮
.局部变量 按钮组, 按钮, , "2"
当前 ＝ 取标记组件 (33)
复制窗口组件 (当前, 按钮组 [2])
按钮组 [2].标记 ＝ “88”
按钮组 [2].发送信息 (245, , )
标签1.标题 ＝ 轨迹 ＋ 到文本 (当前 ＝ 普通 且 当前 ＝ _启动窗口.取标记组件 (33)) ＋ 到文本 (当前 ≠ 按钮组 [2]) ＋ 到文本 (按钮1 ＝ 取事件组件 ())
.子程序 _普通_被单击
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
第二个.发送信息 (245, 0, 0)
轨迹 ＝ 轨迹 ＋ 当前.标记 ＋ 到文本 (当前 ＝ 取事件组件 ())
.子程序 _第二个_被单击
.局部变量 当前, 按钮
当前 ＝ 取事件组件 ()
轨迹 ＝ 轨迹 ＋ 当前.标记
)ecc";
    result = execute({});
    test(result == "2288真真真真\n", "组件变量数组、嵌套事件源、取标记组件 " + result);
    p.files[unit] = R"ecc(.版本 2
.程序集 窗口程序集1
.子程序 _按钮1_被单击
.局部变量 当前, 按钮
.局部变量 控件组, 按钮, , "1"
当前 ＝ 普通
控件组 [1] ＝ 第二个
改名 (普通, “单名”)
改名 (_启动窗口.第二个, “限定”)
改名 (本窗口.按钮1, “自身”)
改名和切换 (当前, “改名”)
改名和切换 (控件组 [1], “组内”)
标签1.标题 ＝ 普通.标题 ＋ “/” ＋ 第二个.标题 ＋ “/” ＋ 按钮1.标题 ＋ “/” ＋ 当前.标题 ＋ “/” ＋ 控件组 [1].标题
.子程序 改名
.参数 项, 按钮, 参考
.参数 名称, 文本型
项.标题 ＝ 名称
.子程序 改名和切换
.参数 项, 按钮, 参考
.参数 名称, 文本型
项.标题 ＝ 项.标题 ＋ 名称
项 ＝ 按钮1
)ecc";
    result = execute({});
    test(result == "单名改名/限定组内/自身/自身/自身\n",
         "参考组件区分设计器控件、变量与数组元素 " + result);
    auto wrong = p;
    wrong.files[unit].replace("改名 (普通,", "改名 (标签1,");
    reject([&] { compile(wrong, Output::Check); }, "需要 按钮 组件");
}
} // namespace

void exampleTests() {
    testExamples();
    testFiles();
    testEventTransfer();
}
} // namespace e::tests
