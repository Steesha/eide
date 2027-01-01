#include "compiler.hpp"
#include "dependencies.hpp"
#include "preprocessor.hpp"
#include "syntax.hpp"
#include "wire.hpp"
#include <QCoreApplication>
#include <QProcess>
#include <QTextStream>

using namespace e;
namespace {
Project program(const Str &body) {
    auto p = Project::create("类语义", false);
    p.files[p.paths("源码").first()] =
        (".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n" + body + "\n").toUtf8();
    return p;
}
Str run(const Project &p) {
    BuildDirectory temp;
    require(temp.isValid(), "无法创建编译目录");
    auto file = temp.filePath("class-test");
#ifdef Q_OS_WIN
    file += ".exe";
#endif
    build(p, file);
    QProcess app;
    app.setProcessChannelMode(QProcess::MergedChannels);
    app.start(file, QStringList{});
    require(app.waitForStarted() && app.waitForFinished(15000), "启动测试失败 " + app.errorString());
    auto text = Str::fromUtf8(app.readAll()).replace("\r\n", "\n");
    require(app.exitStatus() == QProcess::NormalExit && app.exitCode() == 0, "运行失败 " + text);
    return text;
}
Project verify(const Str &name, const Str &body, const Str &expected) {
    auto p = program(body);
    auto before = p.files;
    auto output = run(p);
    require(output == expected, name + " 原生结果\n" + output);
    auto raw = encodeLegacy(p, {});
    require(before == p.files, name + " 改动了源文件");
    auto old = decodeLegacy(raw, {});
    require(raw == encodeLegacy(old, {}), name + " 原格式重新导出发生变化");
    for (auto &f : old.paths("源码")) {
        auto code = old.files.value(f);
        for (auto extension :
             {".作用域", ".自动释放", ".RAII", ".构造", ".析构", "override", " final", " 重写", " 终结"})
            require(!code.contains(extension), name + " 未展开 " + extension);
    }
    output = run(old);
    require(output == expected, name + " 原格式导回结果\n" + output);
    return old;
}
void reject(const Str &body, const Str &message) {
    auto p = program(body);
    for (bool exporting : {false, true}) {
        try {
            if (exporting)
                encodeLegacy(p, {});
            else
                compile(p, Output::Check);
        } catch (const Error &x) {
            require(x.message.contains(message) && x.message.contains("程序集1.ecc:"),
                    "错误提示应当包含位置及 " + message + "\n" + x.message);
            continue;
        }
        fail("没有报告错误 " + message);
    }
}
void classes() {
    verify("复制后由最后一个参考成员释放资源", R"ecc(.局部变量 甲, 资源
.局部变量 乙, 资源
甲.置值 (19)
乙 ＝ 甲
甲.重置 ()
甲.置值 (26)
调试输出 (乙.取值 (), 甲.取值 (), 释放数)
乙.重置 ()
调试输出 (释放数)
返回 (0)

.全局变量 释放数, 整数型
.数据类型 资源引用
.成员 实例, 资源实体, 参考
.类 资源实体
.程序集变量 编号, 整数型
.子程序 _销毁
.如果真 (编号 ≠ 0)
    释放数 ＝ 释放数 ＋ 1
.如果真结束
.子程序 修改, , 公开
.参数 新编号, 整数型
编号 ＝ 新编号
.子程序 编号值, 整数型, 公开
返回 (编号)
.类 资源
.程序集变量 保留, 资源引用
.子程序 _初始化
重置 ()
.子程序 重置, , 公开
.局部变量 新实例, 资源实体
保留.实例 ＝ 新实例
.子程序 置值, , 公开
.参数 新值, 整数型
保留.实例.修改 (新值)
.子程序 取值, 整数型, 公开
返回 (保留.实例.编号值 ()))ecc",
           "19 26 0\n1\n");
    auto p = verify(
        "继承和虚调用", R"ecc(.局部变量 子, 派生类
.局部变量 项, 基类, , "0"
加入成员 (项, 子)
调试输出 (项[1].间接调用 ())
返回 (0)
.类 基类
.构造   ' 基类构造
调试输出 (“构造” ＋ 间接调用 ())
.析构
调试输出 (“销毁” ＋ 间接调用 ())
.子程序 间接调用, 文本型, 公开
返回 (名称 ())
.子程序 名称, 文本型, 公开
返回 (“基类”)
.类 派生类, 基类, 公开 终结
.类变量 成员, 日志对象
.构造函数 ()
调试输出 (“构造” ＋ 间接调用 ())
.析构函数 ()
调试输出 (“销毁” ＋ 间接调用 ())
.子程序 名称, 文本型, 公开 override final
返回 (“派生”)
.类 日志对象
.子程序 _初始化
调试输出 (“构造成员”)
.子程序 _销毁
调试输出 (“销毁成员”))ecc",
        "构造成员\n构造派生\n构造派生\n派生\n销毁派生\n销毁派生\n销毁成员\n销毁派生\n销毁派生\n销毁成员\n");
    auto source = Source::parse(p);
    require(source.units[1].methods.first().name() == "_初始化" &&
                source.units[1].methods[1].name() == "_销毁" &&
                source.units[2].head.fields.value(1) == "基类" &&
                source.units[2].methods.last().head.fields.value(2) == "公开",
            "构造、析构和公开属性应降为原版声明");
    verify("按首次引用顺序初始化和释放数组、局部和全局对象", R"ecc(.局部变量 最后一个, 记录
.局部变量 未使用, 记录
.局部变量 项, 记录, , "2"
.如果真 (假)
调试输出 (未使用.取序号 ())
.如果真结束
调试输出 (项[1].取序号 (), 项[2].取序号 (), 最后一个.取序号 (), A.取序号 (), Z.取序号 ())
返回 (0)
.全局变量 次序, 整数型
.全局变量 Z, 记录
.全局变量 A, 记录
.类 记录
.类变量 序号, 整数型
.构造
次序 ＝ 次序 ＋ 1
序号 ＝ 次序
.析构
调试输出 (序号)
.子程序 取序号, 整数型, 公开
返回 (序号))ecc",
           "3 4 5 1 2\n3\n4\n5\n1\n2\n");
    verify("批量删除按下标释放指定范围内的数组成员", R"ecc(.局部变量 项, 记录, , "0"
重定义数组 (项, 假, 5)
删除成员 (项, 2, 3)
调试输出 (取数组成员数 (项))
清除数组 (项)
返回 (0)
.全局变量 次序, 整数型
.类 记录
.类变量 序号, 整数型
.构造
次序 ＝ 次序 ＋ 1
序号 ＝ 次序
.析构
调试输出 (序号))ecc",
           "2\n3\n4\n2\n1\n5\n");
    verify("全局对象先处理本方法再处理调用，动态分支和嵌套字段在入口构造", R"ecc(.局部变量 不使用, 包
.局部变量 仅分支, 记录
.局部变量 条件, 逻辑型
.局部变量 当前, 包
调试输出 (“开始”)
调用 ()
调试输出 (当前.对象.取值 (), 甲.取值 ())
.如果真 (假)
未使用 ()
.如果真结束
.如果真 (条件)
调试输出 (仅分支.取值 ())
.如果真结束
返回 (0)
.子程序 调用
调试输出 (乙.取值 ())
.子程序 未使用
调试输出 (丙.取值 ())
.数据类型 包
.成员 对象, 记录
.全局变量 乙, 记录
.全局变量 丙, 记录
.全局变量 甲, 记录
.全局变量 次序, 整数型
.类 记录
.类变量 序号, 整数型
.构造
次序 ＝ 次序 ＋ 1
序号 ＝ 次序
调试输出 (“构”, 序号)
.析构
调试输出 (“析”, 序号)
.子程序 取值, 整数型, 公开
返回 (序号))ecc",
           "构 1\n构 2\n构 3\n构 4\n开始\n2\n3 1\n析 3\n析 4\n析 1\n析 2\n");
    verify("基类和派生类同名的私有字段分别存储", R"ecc(.局部变量 实例, 子
调试输出 (实例.取值 (), 实例.取基 ())
返回 (0)
.类 基本
.类变量 值, 整数型
.构造
值 ＝ 1
.子程序 取基, 整数型, 公开
返回 (值)
.类 子, 基本
.类变量 值, 整数型
.构造
值 ＝ 2
.子程序 取值, 整数型, 公开
返回 (值))ecc",
           "2 1\n");
    verify("派生类可以直接调用基类内部方法", R"ecc(.局部变量 实例, 子
调试输出 (实例.取值 ())
返回 (0)
.类 基本
.类变量 值, 整数型
.构造
值 ＝ 1
.子程序 取基, 整数型
返回 (值)
.类 子, 基本
.子程序 取值, 整数型, 公开
返回 (取基 () ＋ 2))ecc",
           "3\n");
    reject(R"ecc(.局部变量 参数, 工具
调试输出 (“开始”)
参数.设置 (7)
调试输出 (参数.取值 ())
返回 (0)
.类 基本
.类变量 值, 整数型
.子程序 设置, , 公开
.参数 新值, 整数型
值 ＝ 新值
.子程序 取值, 整数型, 公开
返回 (值)
.类 工具, 基本
.子程序 取值, 整数型, 公开
返回 (值 ＋ 1))ecc",
           "基类变量");
    reject(R"ecc(.局部变量 实例, 基本
调试输出 (实例.取值 ())
返回 (0)
.类 基本
.子程序 取值, 整数型
返回 (7))ecc",
           "不能访问未公开的方法");
    reject(R"ecc(.局部变量 实例, 基本
调试输出 (实例.查看 (实例))
返回 (0)
.类 基本
.子程序 取值, 整数型
返回 (5)
.子程序 查看, 整数型, 公开
.参数 目标, 基本
返回 (目标.取值 ()))ecc",
           "不能访问未公开的方法");
    reject(R"ecc(.局部变量 实例, 子
实例.值 ＝ 7
调试输出 (实例.取值 ())
返回 (0)
.类 基本
.类变量 值, 整数型
.子程序 取值, 整数型, 公开
返回 (值)
.类 子, 基本
.子程序 查看, 整数型, 公开
返回 (取值 ()))ecc",
           "基类变量");
    auto marked = program(R"ecc(返回 (0)
.类 丙, 乙, 公开 密封
.子程序 获取, 整数型, 公开 重写 终结
.参数 名称, 文本型, 参考 可空
返回 (3)
.类 乙, 甲
.类 甲
.子程序 获取, 整数型, 公开
.参数 任意, 文本型, 可空 参考
返回 (1))ecc");
    compile(marked, Output::Check);
    auto expanded = Source::parse(marked);
    require(expanded.units[1].sealed && expanded.units[1].methods.first().explicitOverride &&
                expanded.units[1].methods.first().sealed,
            "多层继承的重写与密封");
    reject("返回 (0)\n.类 甲, 甲\n.子程序 测试, , override", "类循环继承");
    reject("返回 (0)\n.类 父, , 终结\n.类 子, 父", "不能继承终结类");
    reject("返回 (0)\n.类 父\n.子程序 测试, , final\n.类 中, 父\n.类 子, 中\n.子程序 测试",
           "不能覆盖终结方法");
    reject("返回 (0)\n.类 甲\n.子程序 测试, , 重写", "未找到基类");
    reject("返回 (0)\n.类 甲\n.子程序 测试, 文本型\n.类 乙, 甲\n.子程序 测试, 整数型, override",
           "签名不一致");
    reject(
        "返回 (0)\n.类 甲\n.子程序 测试\n.参数 甲, 整数型, 参考\n.类 乙, 甲\n.子程序 测试, , 覆盖\n.参数 乙, 整数型",
        "签名不一致");
    reject("返回 (0)\n.子程序 测试, , 重写", "只能用于类方法");
    reject("返回 (0)\n.构造", "只能用于类");
    reject("返回 (0)\n.类 甲\n.构造\n.参数 x, 整数型", "不接受参数");
    reject("返回 (0)\n.类 甲\n.构造\n.子程序 _初始化", "重复的生命周期方法");
    reject("返回 (0)\n.类 甲\n.子程序 _销毁, , final", "生命周期方法不能");
}
void legacyDeclarations() {
    auto roundTrip = [](const Project &p) {
        auto binary = encodeLegacy(p, {});
        auto restored = decodeLegacy(binary, {});
        require(encodeLegacy(restored, {}) == binary, "原格式声明往返不一致");
        return restored;
    };
    auto declared = program(R"ecc(返回 (0)
.类 父类
.子程序 更新, , 公开
.参数 原值, 整数型, 参考 可空
.类 子类, 父类
.子程序 更新, , 公开 重写
.参数 新值, 整数型, 传址 可空, 传址备注
新值 ＝ 7)ecc");
    compile(declared, Output::Check);
    auto method = Source::parse(roundTrip(declared)).units.last().methods.first();
    require(method.params.first().fields.value(2) == "参考 可空" &&
                method.params.first().fields.value(3) == "传址备注",
            "重写方法的传址别名及原备注");
    reject(
        "返回 (0)\n.类 甲\n.子程序 测试\n.参数 a, 整数型, 传址\n.类 乙, 甲\n.子程序 测试, , 重写\n.参数 b, 整数型",
        "签名不一致");
    // Import and export declarations only. The sample DLL is never loaded.
    auto dll =
        program("返回 (0)\n.DLL命令 示例, 整数型, \"示例.dll\", \"Sample\"\n.参数 值, 整数型, 传址 可空");
    auto parameter = Source::parse(roundTrip(dll)).declarations.last();
    require(parameter.directive == "参数" && parameter.fields.value(2) == "参考 可空",
            "DLL 声明保留传址位");

    auto drafts = program(R"ecc(.自动释放 (调试输出 (“方法收尾”))
.草稿 如果真, “待补”
.自动释放 (调试输出 (“分支收尾”))
.如果真结束
.禁用 .草稿 如果, “待补”
.自动释放 (调试输出 (“顺序收尾”))
.否则
.如果结束
调试输出 (“正文”)
返回 (0))ecc");
    auto draftCopy = roundTrip(drafts);
    auto body = Source::parse(draftCopy).units.first().methods.first().body;
    require(body.size() == 11 && body[0].directive == "草稿" && body[1].text.contains("分支收尾") &&
                body[2].directive == "如果真结束" && body[3].directive == "禁用" &&
                body[4].directive == "否则" && body[5].directive == "如果结束" &&
                body[6].text.contains("正文") && body[8].text.contains("顺序收尾") &&
                body[9].text.contains("方法收尾") && body[10].text.startsWith("返回"),
            "草稿条件的分支清理与禁用语义\n" + utf8(draftCopy.files[draftCopy.editableSources().first()]));

    auto p = roundTrip(program("返回 (0)\n.程序集 标记\n.子程序 读取, 整数型, 公开\n返回 (1)"));
    auto file = p.editableSources().last();
    p.files[file].replace(".程序集 标记", "#ifdef WIN32\n.类 标记, , 公开\n#else\n.程序集 标记\n#endif");
    p = roundTrip(p);
    auto cls = Source::parse(p).units.last();
    require(cls.head.directive == "类" && cls.head.fields.value(2) == "公开" && cls.methods.size() == 1,
            "原版程序集转为公开类需使用类编号");
    auto layout = p.index["原格式"].toObject();
    auto order = layout["段序"].toArray();
    int pos = -1;
    for (int i = 0; i < order.size(); ++i)
        if (order.at(i).toObject()["段"] == 11)
            pos = i;
    require(pos >= 0, "缺少公开类辅助记录");
    auto record = order.at(pos).toObject();
    auto unknown = wire::pack({0x49123456, 0, 0x49123457, 0x20, 0x49123457, 0x40});
    record["内容"] = wire::bin(wire::bytes(record["内容"]) + unknown);
    order[pos] = record;
    layout["段序"] = order;
    p.index["原格式"] = layout;
    p = roundTrip(p);
    p.files[p.editableSources().last()].replace(".类 标记, , 公开", ".程序集 标记");
    p = roundTrip(p);
    require(Source::parse(p).units.last().head.directive == "程序集", "类转普通程序集不能保留类编号");
    auto remaining = p.index["原格式"].toObject()["段序"].toArray().at(pos).toObject();
    require(wire::bytes(remaining["内容"]) == unknown, "只删除已转换类的公开记录，保留原始未知记录");
    auto window = roundTrip(Project::create("窗口", true));
    window.files[window.editableSources().first()].replace(".程序集 窗口程序集1", ".类 窗口程序集1");
    try {
        encodeLegacy(window, {});
    } catch (const Error &e) {
        require(e.message.contains("窗口程序集不能转换为类"), "窗口程序集改类的错误提示 " + e.message);
        return;
    }
    fail("错误地接受了窗口程序集转类");
}
void modules() {
    BuildDirectory folder;
    require(folder.isValid(), "无法创建模块目录");
    auto module = Project::create("模块基类", false);
    module.index["类型"] = "易模块";
    module.files[module.paths("源码").first()] = R"ecc(.版本 2
.类 公开基类, , 公开
.构造
调试输出 (“模块构造”)
.析构
调试输出 (“模块析构”)
.子程序 入口, 整数型, 公开 易包 final
.自动释放 (调试输出 (“模块收尾”))
返回 (计算 (4))
.子程序 计算, 整数型, 公开
.参数 数, 整数型
返回 (数)
)ecc";
    auto path = folder.filePath("模块基类.ec");
    auto raw = encodeLegacy(module, {});
    auto back = decodeLegacy(raw, {});
    require(encodeLegacy(back, {}) == raw, "原格式模块往返");
    auto api = Source::parse(back);
    require(api.units.first().head.fields.value(2) == "公开" &&
                api.units.first().methods[2].head.fields.value(2) == "公开",
            "原格式模块保留公开类和公开方法");
    saveFile(path, raw);
    auto p = program(R"ecc(.局部变量 实例, 本地类
调试输出 (实例.入口 ())
返回 (0)
.类 本地类, 公开基类, 终结
.子程序 计算, 整数型, 公开 易包 重写 终结
.参数 数, 整数型
返回 (数 ＋ 1))ecc");
    p.root = folder.path();
    Dependencies::addModule(p, path);
    const Str expected = "模块构造\n模块收尾\n5\n模块析构\n";
    require(run(p) == expected, "未正确重写易模块基类的方法");
    auto data = encodeLegacy(p, {});
    auto client = decodeLegacy(data, {});
    client.root = folder.path();
    require(encodeLegacy(client, {}) == data && run(client) == expected, "导出后应保留易模块继承关系");
}
void debugLifetime() {
    auto p = program(R"ecc(.局部变量 实例, 日志
.局部变量 __ecc_返回值1, 整数型
#如果 已定义(__ECC__)
.自动释放 (收尾 (实例))
返回 (__ecc_返回值1)
#如果结束
.子程序 收尾
.参数 对象, 日志
全局.记录 ()
.全局变量 全局, 日志)ecc");
    p.add("源码", "源码/日志.ecc", R"ecc(.版本 2
.类 日志, 基类, 公开 终结
.子程序 记录, , 公开 重写
.析构
记录 ()
)ecc");
    p.add("源码", "源码/基类.ecc", ".版本 2\n.类 基类\n.子程序 记录, , 公开\n");
    auto source = Source::parse(preprocess(p));
    const auto &method = source.units.first().methods.first();
    require(method.locals.size() == 3 && !method.locals[1].synthetic && method.locals[2].synthetic &&
                method.locals[2].name() == "__ecc_返回值2",
            "调试时应仅隐藏真正的临时变量");
    QVector<int> visible;
    int hidden = 0;
    for (auto &line : method.body) {
        if (line.text.isEmpty())
            continue;
        require(line.file == method.head.file, "清理语句保留原始文件");
        if (line.synthetic) {
            ++hidden;
            require(line.number == 8 && line.parse().text == "返回", "内部返回应保留诊断位置");
        } else
            visible << line.number;
    }
    require(hidden == 1 && visible == QVector<int>{8, 7}, "返回求值后仅单步到清理语句");
    auto ir = compile(p, Output::IR, true);
    auto value = ir.indexOf("call void @e_trace_line(i32 8)");
    auto cleanup = ir.indexOf("call void @e_trace_line(i32 7)", value);
    auto release = ir.indexOf("call void @e_release(", cleanup);
    auto leave = ir.indexOf("call void @e_trace_leave(", cleanup);
    require(ir.count("call void @e_trace_bind(") == 3 && ir.count("call void @e_trace_line(i32 8)") == 1,
            "返回断点不重复，变量表只绑定用户声明");
    require(value >= 0 && cleanup > value && release > cleanup && leave > release,
            "释放局部对象时保留调用帧");
    auto start = ir.indexOf("define i32 @main(");
    auto global = ir.indexOf("call void @e_release(", start);
    auto end = ir.indexOf("call void @e_trace_end(", start);
    require(start >= 0 && global > start && end > global, "全局对象释放后才结束调试");
}
void scopes() {
    verify("作用域与提前返回", R"ecc(.局部变量 原值, 整数型
.局部变量 结果, 整数型
原值 ＝ 4
.自动释放 (调试输出 (“最外层”))
.作用域
.RAII (调试输出 (“获取”), 调试输出 (“释放”))
.自动释放 (调试输出 (“后注册”))
.作用域结束
结果 ＝ 提前返回 (原值)
调试输出 (结果, 原值)
返回 (0)
.子程序 提前返回, 整数型
.参数 原值, 整数型, 参考
.局部变量 __ecc_返回值1, 整数型
__ecc_返回值1 ＝ 3
.自动释放 (改写 (原值))
.如果 (原值 ＞ 0)
.自动释放 (调试输出 (“正数”))
返回 (原值 ＋ __ecc_返回值1)
.否则
.自动释放 (调试输出 (“负数”))
返回 (-1)
.如果结束
.子程序 改写
.参数 数, 整数型, 参考
数 ＝ 9)ecc",
           "获取\n后注册\n释放\n正数\n7 9\n最外层\n");
    verify("自动释放保留返回表达式的优先级", R"ecc(调试输出 (比较 (1))
调试输出 (比较 (2))
调试输出 (组合 ())
返回 (0)
.子程序 比较, 逻辑型
.参数 数, 整数型
.自动释放 (调试输出 (数))
返回 (数 ＝ 1)
.子程序 组合, 逻辑型
.RAII (调试输出 (“收尾”))
返回 (真 且 假 或 假))ecc",
           "1\n真\n2\n假\n收尾\n假\n");
    verify("数据类型返回值在局部对象析构前复制", R"ecc(.局部变量 结果, 包
源.值 ＝ 1
结果 ＝ 普通返回 ()
调试输出 (结果.值, 源.值)
源.值 ＝ 2
结果 ＝ 带清理返回 ()
调试输出 (结果.值, 源.值)
返回 (0)
.子程序 普通返回, 包
.局部变量 临时, 守卫
临时.使用 ()
返回 (源)
.子程序 带清理返回, 包
.局部变量 临时, 守卫
临时.使用 ()
.自动释放 (调试输出 (“收尾”))
返回 (源)
.全局变量 源, 包
.数据类型 包
.成员 值, 整数型
.类 守卫
.子程序 使用, , 公开
.析构
源.值 ＝ 9)ecc",
           "1 9\n收尾\n2 9\n");
    verify("循环跳转与多分支", R"ecc(.局部变量 步, 整数型
.自动释放 (调试输出 (“最后”))
.计次循环首 (4, 步)
.自动释放 (调试输出 (步))
.如果真 (步 ＝ 1)
.自动释放 (调试输出 (“继续”))
到循环尾 ()
.如果真结束
.判断开始 (步 ＝ 0)
.自动释放 (调试输出 (“零”))
.判断 (步 ＝ 2)
.自动释放 (调试输出 (“分支”))
.默认
.作用域
.RAII (调试输出 (“跳出”))
跳出循环 ()
.作用域结束
.判断结束
.计次循环尾 ()
返回 (0))ecc",
           "继续\n1\n分支\n2\n跳出\n3\n最后\n");
    // Compared with the Windows 5.9 IDE. Variables are passed by address,
    // but assignment, array insertion and return produce independent values.
    verify("类参数、赋值与返回副本", R"ecc(.局部变量 源, 计数
.局部变量 副本, 计数
源.设置 (10)
副本 ＝ 源
副本.设置 (20)
更改 (源)
调试输出 (源.读取 (), 副本.读取 ())
副本 ＝ 暂存 (源)
调试输出 (源.读取 (), 副本.读取 ())
返回 (0)
.子程序 更改
.参数 传入, 计数
传入.设置 (30)
.子程序 暂存, 计数
.参数 传入, 计数
.自动释放 (传入.设置 (40))
返回 (传入)
.类 计数
.类变量 值, 整数型
.构造
调试输出 (“创建”)
.析构
调试输出 (“销毁”, 值)
.子程序 读取, 整数型, 公开
返回 (值)
.子程序 设置, , 公开
.参数 目标, 整数型
值 ＝ 目标)ecc",
           "创建\n创建\n销毁 0\n30 20\n销毁 30\n销毁 20\n40 30\n销毁 40\n销毁 30\n");
    verify("数据类型与数组参数直接引用调用方", R"ecc(.局部变量 项目, 表项
.局部变量 数, 整数型, , "2"
改写 (项目, 数)
调试输出 (项目.值, 数[1])
返回 (0)
.子程序 改写
.参数 资料, 表项
.参数 目标, 整数型, 数组
资料.值 ＝ 7
目标[1] ＝ 22
.数据类型 表项
.成员 值, 整数型)ecc",
           "7 22\n");
    verify("类返回值复制对象且不额外构造", R"ecc(.局部变量 实例, 箱
接收 (直接转交 (实例))
接收 (转交 (实例))
调试输出 (实例.内容 ())
返回 (0)
.子程序 接收
.参数 实例, 箱
实例.增加 ()
.子程序 直接转交, 箱
.参数 实例, 箱
返回 (实例)
.子程序 转交, 箱
.参数 实例, 箱
.自动释放 (调试输出 (“收尾”))
返回 (实例)
.子程序 加入成员
调试输出 (“不应当调用用户的同名命令”)
.类 箱
.类变量 数, 整数型
.构造
调试输出 (“创建”)
.析构
调试输出 (“销毁”)
.子程序 增加, , 公开
数 ＝ 数 ＋ 1
.子程序 内容, 整数型, 公开
返回 (数))ecc",
           "创建\n销毁\n收尾\n销毁\n销毁\n0\n销毁\n");
    verify("类返回值下的库名和命令名同时重名", R"ecc(.局部变量 krnln, 容器
调试输出 (krnln.加入成员 ())
显示 (转交 (krnln))
返回 (0)
.子程序 加入成员
调试输出 (“调用错误”)
.子程序 显示
.参数 对象, 容器
调试输出 (对象.加入成员 ())
.子程序 转交, 容器
.参数 krnln, 容器
.自动释放 (调试输出 (“收尾”))
返回 (krnln)
.类 容器
.子程序 加入成员, 整数型, 公开
返回 (42))ecc",
           "42\n收尾\n42\n");
    verify("赋值获取和嵌套循环", R"ecc(.局部变量 外, 整数型
.局部变量 内, 整数型
.局部变量 数, 整数型
.禁用 .自动释放 (调试输出 (“不运行”))
.RAII (数 ＝ 3, 调试输出 (数))
.变量循环首 (1, 2, 1, 外)
.自动释放 (调试输出 (外))
.计次循环首 (2, 内)
.自动释放 (调试输出 (“内”))
跳出循环 ()
.计次循环尾 ()
调试输出 (“外”)
.变量循环尾 ()
数 ＝ 数 ＋ 2
返回 (0))ecc",
           "内\n外\n1\n内\n外\n2\n5\n");
    verify("禁用的控制块不引入作用域", R"ecc(.禁用 .计次循环首 (4, )
.自动释放 (调试输出 (“循环”))
.禁用 .计次循环尾 ()
.禁用 .如果 (假)
.RAII (调试输出 (“真分支”))
.否则
.RAII (调试输出 (“假分支”))
.如果结束
调试输出 (“继续”)
返回 (0))ecc",
           "继续\n假分支\n真分支\n循环\n");
    verify("禁用草稿条件保留正文和外层清理顺序", R"ecc(.禁用 .草稿 如果真, “待补”
.自动释放 (调试输出 (“一”))
调试输出 (“甲”)
.如果真结束
.禁用 .草稿 如果, “待补”
.自动释放 (调试输出 (“二”))
.否则
调试输出 (“乙”)
.如果结束
调试输出 (“继续”)
返回 (0))ecc",
           "甲\n乙\n继续\n二\n一\n");
    reject(".作用域\n返回 (0)", "缺少 .作用域结束");
    reject(".作用域结束", "不匹配");
    reject(".自动释放 ()", "清理调用");
    reject(".RAII (返回 (1))", "清理调用");
    reject(".RAII.其他 (调试输出 (1))", "清理调用");
    reject(".自动释放 (42, 调试输出 (1))", "获取调用");
    reject(".作用域\n.如果真 (真)\n.作用域结束\n.如果真结束", "不匹配");
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        legacyDeclarations();
        debugLifetime();
        if (app.arguments().contains("--debug-ir")) {
            QTextStream(stdout) << Str("类生命周期调试信息通过") << Qt::endl;
            return 0;
        }
        classes();
        modules();
        scopes();
        QTextStream(stdout) << Str("重写、终结、生命周期、作用域清理与原格式兼容通过") << Qt::endl;
    } catch (const std::exception &x) {
        QTextStream(stderr) << Str::fromUtf8(x.what()) << Qt::endl;
        return 1;
    }
    return 0;
}
