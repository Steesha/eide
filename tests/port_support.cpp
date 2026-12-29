#include "port_test.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include "preprocessor.hpp"

namespace e::test {
void supportTests() {
    BuildDirectory dir;
    require(dir.isValid(),"创建源码支持库测试目录失败");
    auto lib=Project::createSupport("文本处理");
    lib.index["枚举"]=List{Json{{"编号",1},{"名称","保留类型"},{"成员",List{}},{"保留空枚举",true}},
                        Json{{"编号",4},{"名称","按键类"},
                            {"成员",List{List{"键a",97},List{"",QJsonValue::Null},List{"键A",65}}}}};
    lib.index["类型编号"]=Json{{"定长参数",3}};
    lib.index["命令编号"]=Json{{"向量累加",19},{"更新首项",20}};
    lib.index["隐式参考"]=Json{{"累计参数",List{0}}};
    lib.index["不可用命令"]=List{Json{{"编号",2},{"名称","外部对象"},{"说明","当前目标没有相应的 COM 接口"},
                                           {"返回","整数型"},{"参数",List{"名字 文本型","[次数 整数型]"}},{"默认值",Json{{"1",10}}}}};
    lib.index["参数名"]=Json{{"向量累加",Json{{"0","3D数据"}}}};
    lib.index["可变参数"]=List{"取参数项"};
    lib.index["名称或索引"]=Json{{"按名称查找",List{0}}};
    lib.index["英文名"]=Json{{"向量累加","sum"}};
    lib.index["值或数组"]=Json{{"向量累加",List{0}},{"更新首项",List{0}}};
    lib.files[lib.paths("源码").first()]=R"ecc(.版本 2
.常量 库文本, “甲乙”, 公开
.常量 计数基数, 10, 公开
.常量 比例值, 1.5, 公开
.常量 已就绪, 真, 公开
.数据类型 组合参数, 公开
.成员 资料, 定长参数
.成员 按键, 按键类
.数据类型 定长参数, 公开
.成员 名称, 文本型
.成员 数量, 整数型
.程序集 文本与数组
.程序集变量 累计, 整数型
.程序集变量 名册, 文本型, , "2"
.子程序 累计参数, 整数型, 公开
.参数 值, 组合参数, 参考
值.资料.数量 ＝ 值.资料.数量 ＋ 2
返回 (值.按键)
.子程序 生成名单, 文本型[], 公开
.参数 内容, 定长参数
.参数 后缀, 文本型, 可空
累计 ＝ 累计 ＋ 内容.数量
名册 [1] ＝ 内容.名称
.如果真 (是否为空 (后缀))
    名册 [2] ＝ 到文本 (累计)
    返回 (名册)
.如果真结束
名册 [2] ＝ 后缀
返回 (名册)
.子程序 空名单, 文本型[], 公开
返回 ({})
.子程序 向量累加, 整数型, 公开
.参数 数据, 整数型, 数组
.局部变量 项, 整数型
.局部变量 结果, 整数型
.计次循环首 (取数组成员数 (数据), 项)
    结果 ＝ 结果 ＋ 数据 [项]
.计次循环尾 ()
返回 (结果)
.子程序 更新首项, , 公开
.参数 数据, 整数型, 参考 数组
数据 [1] ＝ 数据 [1] ＋ 3
.子程序 键值, 整数型, 公开
.参数 编号, 按键类
返回 (编号)
.子程序 接收通知, 逻辑型, 公开
.参数 通知, 子程序指针
返回 (指针是否有效 (通知))
.子程序 取参数项, 通用型, 公开
.参数 位置, 整数型
.参数 参数, 通用型, 数组
返回 (参数 [位置])
.子程序 回填参数, 通用型, 公开
.参数 值, 通用型
.参数 输出, 通用型, 参考 可空
.如果真 (是否为空 (输出))
    返回 (值)
.如果真结束
输出 ＝ 值
返回 (输出)
.子程序 按名称查找, 文本型, 公开
.参数 索引, 文本型
返回 (索引 ＋ “号”)
)ecc";
    auto file=dir.filePath("源码 库/文本处理.eproj");
    lib.write(file);
    auto api=loadSupport(file,MacroTarget::host());
    require(api.signatures.value(19).english=="sum" && api.nativeRecords.contains(3) &&
            api.signatures.value(19).args==QStringList{"3D数据 整数型"} &&
            api.implementations.value(19).line>10 && QFileInfo(api.implementations.value(19).file).exists(),
            "源码支持库的命令、数据类型编号和定义位置");
    require(api.commands.value(2)=="外部对象" && api.signatures.value(2).args==QStringList{"名字 文本型","[次数 整数型]"} &&
            api.signatures.value(2).defaults.value(1)==10 && api.enums.contains(1) && api.enums.value(1).isEmpty() &&
            !api.nativeSymbols.contains(2) && !api.implementations.contains(2),
            "为暂不可用的原版命令保留编号和参数提示");
    require(api.enumOrder.value(4)==QStringList{"键a","","键A"} && !api.enums.value(4).contains("") &&
            api.signatures.value(api.commands.indexOf("累计参数")).args==QStringList{"值 组合参数"},
            "保留 SDK 枚举槽位及隐式参考参数");
    auto app=Project::create("源码库调用",false);
    app.root=dir.path();
    auto &source=app.files[app.paths("源码").first()];
    source=R"ecc(.版本 2
.支持库 文本处理
.程序集 测试
.子程序 接收
.子程序 参数不符
.参数 一, 整数型
.子程序 _启动子程序, 整数型
.局部变量 测试参数, 组合参数
.局部变量 设置, 定长参数
.局部变量 文本数组, 文本型, , "0"
.局部变量 数, 整数型
.局部变量 组合, 整数型, , "2"
.局部变量 内容, 文本型
.局部变量 数据, 字节集
.局部变量 任意, 通用型
设置.名称 ＝ #库文本
设置.数量 ＝ #计数基数
调试输出 (#已就绪, #比例值, 键值 (#按键类.键A), 键值 (#按键类.键a))
文本数组 ＝ 生成名单 (设置, )
调试输出 (文本数组 [1], 文本数组 [2], 生成名单 (设置, ) [2], 生成名单 (设置, “后缀”) [2])
文本数组 ＝ 空名单 ()
调试输出 (取数组成员数 (文本数组), 接收通知 (＆接收))
测试参数.资料 ＝ 设置
测试参数.按键 ＝ #按键类.键A
调试输出 (累计参数 (测试参数), 测试参数.资料.数量, 设置.数量)
数 ＝ 7
组合 [1] ＝ 20
组合 [2] ＝ 30
更新首项 (数)
更新首项 (组合)
调试输出 (数, 组合 [1], 向量累加 (3), 向量累加 (组合), 向量累加 ({1, 2, 3}))
内容 ＝ 取参数项 (2, 2, “甲”, 真)
数 ＝ 取参数项 (1, 42, “甲”, 真)
数据 ＝ 取参数项 (3, 真, 4.5, {65,0,66})
调试输出 (内容, 数, 数据 ＝ {65,0,66}, 取参数项 (3, “文”, 1.5, 假))
任意 ＝ 回填参数 (35, 数)
调试输出 (任意, 数, 回填参数 (“字符串”, 内容), 内容, 回填参数 (4.5, ), 按名称查找 (22))
返回 (0)
)ecc";
    addSupport(app,file);
    addSupport(app,file);
    require(app.index["源码支持库"].toArray().size()==1 &&
            QDir::isRelativePath(app.index["源码支持库"].toArray().at(0).toString()),"支持库路径应该相对且去重");
    expectNative(app,"真 1.5 65 97\n甲乙 10 20 后缀\n0 真\n65 12 10\n10 23 3 53 6\n甲 42 真 假\n35 35 字符串 字符串 4.5 22号\n");
    auto invalid=[&](auto op,const Str &reason) {
        try {op();}
        catch(const Error &error) {
            require(error.message.contains(reason),reason+" 的诊断不明确 "+error.message);
            return;
        }
        fail("应拒绝 "+reason);
    };
    auto blocked=app;
    blocked.files[blocked.paths("源码").first()].replace("返回 (0)","返回 (外部对象 (“测试”))");
    invalid([&]{compile(blocked,Output::Check);},"COM 接口");
    auto duplicate=lib;
    duplicate.index["不可用命令"]=List{Json{{"编号",19},{"名称","冲突"},{"说明","重复"}}};
    invalid([&]{sourceInterface(duplicate,file);},"编号无效或重复");
    auto cycle=lib;
    cycle.files[cycle.paths("源码").first()].replace(".成员 资料, 定长参数",".成员 资料, 组合参数");
    invalid([&]{sourceInterface(cycle,file);},"公开数据类型循环引用");
    auto wrongRef=lib;
    wrongRef.index["隐式参考"]=Json{{"生成名单",List{0}}};
    invalid([&]{sourceInterface(wrongRef,file);},"隐式参考需要声明参考参数");
    invalid([&]{encodeLegacy(app,{});},"源码支持库");
    source.replace("＆接收","＆参数不符");
    invalid([&]{compile(app,Output::Check);},"无参");
    auto wrong=lib;
    wrong.files[wrong.paths("源码").first()].replace("返回 (名册)","返回 (1)");
    invalid([&]{compile(wrong,Output::Check);},"成员类型");
    auto nested=Project::createSupport("目标相关");
    nested.files[nested.paths("源码").first()].prepend("#ifdef ARM64\n#error 平台模拟不支持 ARM64\n#endif\n");
    auto nestedFile=dir.filePath("间接库/目标相关.eproj");
    nested.write(nestedFile);
    auto middle=lib;
    middle.index["源码支持库"]=List{"../间接库/目标相关.eproj"};
    middle.write(file,true);
    auto platform=Dependencies::inspect(app);
    require(platform.problems("Windows-x64").isEmpty() &&
            platform.problems("Windows-arm64").join(" ").contains("平台模拟不支持 ARM64"),
            "支持库间接依赖按该库宏判断架构 "+platform.summary());
    auto loop=lib;
    loop.index["源码支持库"]=List{"文本处理.eproj"};
    loop.write(file,true);
    invalid([&]{sourceProjects(app,true);},"循环引用");
    invalid([&]{compile(app,Output::Check);},"循环引用");
}
} // namespace e::test
