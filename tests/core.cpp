#include "compiler.hpp"
#include "syntax.hpp"
#include "wire.hpp"
#include <QCoreApplication>
#include <QProcess>
#include <QTemporaryDir>
#include <QTextStream>

using namespace e;
namespace {
QTextStream logOut(stdout);
void test(bool ok,const Str &s) {require(ok,"测试失败  "+s);}
template<class F> void reject(F f,const Str &s) {
    try {f();}
    catch(const Error &e) {test(e.message.contains(s),s+"  实际为 "+e.message);return;}
    fail("没有报告预期错误 "+s);
}
Project console(const Str &body) {
    auto p=Project::create("例程",false);
    p.files[p.paths("源码").first()]=(".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n"+body+"\n").toUtf8();
    return p;
}
Str run(const Project &p,QStringList arguments={},int code=0) {
    BuildDirectory temp;
    test(temp.isValid(),"创建临时目录");
    auto file=temp.filePath("本机程序");
#ifdef Q_OS_WIN
    file+=".exe";
#endif
    build(p,file);
    QProcess process;
    auto env=QProcessEnvironment::systemEnvironment();
    env.insert("QT_QPA_PLATFORM","offscreen");process.setProcessEnvironment(env);
    process.start(file,arguments);
    test(process.waitForStarted(),"启动失败 "+process.errorString());
    if(!process.waitForFinished(15000)) {
        process.kill();process.waitForFinished();
        fail("程序执行超时");
    }
    auto err=Str::fromUtf8(process.readAllStandardError());
    test(process.exitStatus()==QProcess::NormalExit && process.exitCode()==code,Str("退出码 %1 ").arg(process.exitCode())+err);
    return (code?err:Str::fromUtf8(process.readAllStandardOutput())).replace("\r\n","\n");
}
void testLexer() {
    using K=TokenKind;
    Str text="．子程序 例子，整数型\r\n  宽度＝１２．５＊(3＋4) ＇ 全角\n"
             "标签.标题 ＝ “引号内的'符号，换行😀” ' 备注\r"
             "命令 (数组[1][下标],, [2020年2月3日], &例子, #常量, 真, 0.85e-2)\n";
    auto tokens=Lexer(text).all();
    int off=0,byte=0;
    auto bytes=text.toUtf8();
    QMap<K,int> counts;
    for(auto &t:tokens) {
        test(t.offset==off && t.byteOffset==byte,"token 偏移连续");
        test(text.mid(off,t.length)==t.raw && bytes.mid(byte,t.byteLength)==t.raw.toUtf8(),"token 原文");
        off+=t.length;byte+=t.byteLength;counts[t.kind]++;
        if(t.raw=="宽度") test(t.line==2 && t.column==3,"行列坐标");
        if(t.raw=="１２．５") test(t.spelling=="12.5","全角数值");
    }
    test(tokens.first().kind==K::Directive && tokens.first().spelling==".子程序" &&
         tokens.last().kind==K::End && tokens.last().line==5,"指令和 EOF");
    test(off==text.size() && byte==bytes.size(),"token 无损重建输入");
    test(counts[K::Comment]==2 && counts[K::Newline]==4 && counts[K::Date]==1 &&
         counts[K::LeftBracket]==2 && counts[K::Hash]==1 && counts[K::Text]==1 && !counts[K::Invalid],"词类");
    auto lines=sourceLines(text,"例.ecc");
    test(lines.size()==4 && lines[0].fields==QStringList{"例子","整数型"},"全角声明与换行");
    test(lines[1].parse().format()=="宽度 ＝ 12.5 × (3 ＋ 4)","表达式优先级");
    test(lines[2].comment=="备注" && lines[2].parse().args.last().text.endsWith("😀"),"引号和注释");
    auto args=lines[3].parse().args;
    test(args.size()==8 && args[2].empty() && args[4].kind==Expr::Pointer,"省略参数与子程序指针");
    test(expression("“字” ＋ \"a\\\"b\"").args.last().text=="a\"b","双引号转义");
    reject([]{splitLine("  调用(“未闭合)",8,"语法.ecc");},"语法.ecc:8  第 6 列");
    reject([]{expression("1 + )");},"第 5 列");
    reject([]{expression(Str(2000,'(')+"1");},"嵌套过深");
    auto partial=Lexer("“漏引号\n.子程序 后续").all();
    test(partial[0].kind==K::Invalid && partial[2].kind==K::Directive,"词法错误可恢复");
}
void testProject() {
    QTemporaryDir temp;
    auto p=Project::create("测试");
    auto file=temp.filePath("示例/工程.eproj");
    p.write(file);
    auto q=Project::read(file);
    test(p.files==q.files && p.index==q.index,"工程读写");
    reject([&]{p.write(file);},"工程已存在");
    auto f=p.paths("源码").first();
    p.files[f]+="' 修改\n";
    p.write(file,true);
    test(p.files==Project::read(file).files,"保存修改");
    reject([]{utf8(Bytes("\xfc\x00",2));},"UTF-8");
    p.add("资源","../逃逸",Bytes());
    reject([&]{p.write(temp.filePath("test.eproj"));},"工程路径无效");
    test(!QFileInfo::exists(temp.filePath("test.eproj")),"出错不留工程文件");
    auto x=Project::create("测试",false);
    x.add("源码","源码/A.ecc","");x.add("源码","源码/a.ecc","");
    reject([&]{x.validate();},"重复工程路径");
    auto bytes=encodeLegacy(q,libraryPath());
    test(bytes.startsWith("CNWTEPRG"),"易语言文件头");
    for(auto len:{0,9,104,bytes.size()-1}) reject([&]{
        decodeLegacy(bytes.left(len),{});
    },"越界");
    bytes[110]=char(bytes[110]^1);
    reject([&]{decodeLegacy(bytes,{});},"校验失败");
}
void testCode() {
    auto p=console(R"ecc(.局部变量 计数，整数型
.局部变量 文本, 文本型
.局部变量 结果, 长整数型
结果 = 5000000000
.变量循环首 (8, 2, -2, 计数)
    .如果真 (计数 ＝ 6)
        到循环尾 ()
    .如果真结束
    加入 (文本, 到文本 (计数))
.变量循环尾 ()
调试输出 (文本, 结果 ＋ 1, 递归 (5))
返回 (0)
.子程序 加入
.参数 目标, 文本型, 参考
.参数 内容, 文本型
目标 ＝ 目标 ＋ 内容
.子程序 递归, 整数型
.参数 n, 整数型
.如果真 (n ≤ 1)
    返回 (1)
.如果真结束
返回 (n × 递归 (n - 1)))ecc");
    auto ir=compile(p,Output::IR);
    test(ir.contains("define i32 @main") && ir.contains("i64") && ir.contains("loop.test"),"LLVM IR");
    test(run(p)=="842 5000000001 120\n","递归、参考参数、长整数、变量循环");
    test(run(console("调试输出 (取文本长度 (“春风”), 取文本左边 (“春风”, 2))"))=="4 春\n","易文本长度和子串");
    auto bad=console(".局部变量 a, 整数型, , \"3\"\n调试输出 (a[0])");
    test(run(bad,{},1).contains("越界"),"数组下标检查");
    reject([]{compile(console("缺少命令 ()"),Output::Check);},"程序集1.ecc:4");
    reject([]{compile(console(".如果真 (真)"),Output::Check);},"缺少 .如果真结束");
    reject([]{compile(console("返回 (“文本”)"),Output::Check);},"不能将");
    reject([]{compile(console("到循环尾 ()"),Output::Check);},"循环内");
    reject([]{compile(console(".如果 (真)\n.否则\n.否则\n.如果结束"),Output::Check);},"重复");
}
void testTypes() {
    auto p=console(R"ecc(.局部变量 原件, 清单
.局部变量 副本, 清单
.局部变量 方法, 子程序指针
原件.名称 ＝ “原件”
原件.明细[2].数 ＝ 42
副本 ＝ 原件
更改 (副本)
方法 ＝ ＆类型测试
调试输出 (原件.名称, 原件.明细[2].数, 副本.名称, 副本.明细[2].数)
调试输出 (类型测试 (), 类型测试 (0), 指针是否有效 (方法))
.子程序 更改
.参数 清单项, 清单, 参考
清单项.名称 ＝ “副本”
清单项.明细[2].数 ＝ 73
.子程序 类型测试, 整数型
.参数 数值, 整数型, 可空
.如果真 (是否为空 (数值))
    返回 (15)
.如果真结束
返回 (数值))ecc");
    p.add("源码","源码/类型.ecc",".版本 2\n.数据类型 清单\n.成员 名称, 文本型\n.成员 明细, 行, , \"2\"\n.数据类型 行\n.成员 数, 整数型\n");
    test(run(p)=="原件 42 副本 73\n15 0 真\n","嵌套数据类型、参考参数、可空参数和子程序指针");
    auto copy=decodeLegacy(encodeLegacy(p,{}),{});
    test(run(copy)==run(p),"自定义数据类型导出后编译");
    // Verified independently in the original Windows parameter table.
    auto methods=copy.index["原格式"].toObject()["程序集"].toArray()[0].toObject()["子程序"].toArray();
    auto flag=[&](int m) {return methods.at(m).toObject()["参数"].toArray().at(0).toObject()["标志"].toInt();};
    test(flag(1)==2 && flag(2)==4,"参考和可空使用原版标志位");
    auto classes=console(R"ecc(.局部变量 众人, 人, , "0"
.局部变量 老师, 教师
.局部变量 学生, 人
加入成员 (众人, 老师)
加入成员 (众人, 学生)
调试输出 (众人[1].称呼 (), 众人[2].称呼 ())
.类 教师, 人
.子程序 称呼, 文本型, 公开
返回 (名字 () ＋ “老师”)
.类 人
.程序集变量 姓, 文本型
.子程序 _初始化
姓 ＝ “张”
.子程序 名字, 文本型
返回 (姓)
.子程序 称呼, 文本型, 公开
返回 (名字 () ＋ “同学”)
.子程序 _销毁
调试输出 (姓))ecc");
    test(run(classes)=="张老师 张同学\n张\n张\n","构造、销毁及虚方法分派");
    auto cyclic=console("返回 (0)\n.类 甲, 乙\n.类 乙, 甲");
    reject([&]{compile(cyclic,Output::Check);},"循环包含");
    reject([&]{compile(console("返回 (0)\n.数据类型 圈\n.成员 成员1, 圈"),Output::Check);},"循环包含");
    reject([&]{compile(console("返回 (0)\n.类 甲\n.子程序 测试\n.类 乙, 甲\n.子程序 测试, 整数型"),Output::Check);},"签名不一致");
}
void testExamples() {
    auto p=Project::read("examples/窗口问候/窗口问候.eproj");
    auto raw=encodeLegacy(p,libraryPath());
    auto q=decodeLegacy(raw,libraryPath());
    test(q.paths("源码").size()==2 && q.paths("窗口").size()==1,"多文件工程");
    test(encodeLegacy(q,{})==raw,"新建工程离线往返");
    test(run(q,{"--ecc-test","--set=编辑框1.内容= 小易 ","--click=按钮1","--read=标签1.标题",
                "--set=编辑框1.内容=","--click=按钮1","--read=标签1.标题"})=="你好，小易！\n你好，朋友！\n","跨程序集按钮事件");
    auto sum=Project::read("examples/循环求和/循环求和.eproj");
    test(run(sum)=="合计为 28\n","多文件控制台程序");
    auto module=Project::create("模块",false);module.index["类型"]="易模块";
    module.files[module.paths("源码").first()]=".版本 2\n.程序集 计算\n.子程序 求平方, 整数型, 公开\n.参数 n, 整数型\n返回 (n × n)\n";
    auto b=encodeLegacy(module,libraryPath());
    auto imported=decodeLegacy(b,libraryPath());
    test(imported.index["类型"]=="易模块" && encodeLegacy(imported,{})==b,"新建易模块往返");
    test(!compile(imported,Output::IR).contains("@main("),"易模块不含入口");
    test(compile(imported,Output::Object).size()>64,"易模块目标文件");
}
void testEditIds() {
    auto source=Project::read("examples/窗口问候/窗口问候.eproj");
    auto roundtrip=[](const Project &project) {return decodeLegacy(encodeLegacy(project,{}),{});};
    auto p=roundtrip(source);
    auto file=p.paths("源码").first();
    auto ids=[](const Project &p) {
        QMap<Str,Id> result;
        for(auto v:p.index["原格式"].toObject()["程序集"].toArray())
            for(auto m:v.toObject()["子程序"].toArray()) {
                auto entry=m.toObject();
                result[entry["名称"].toString()]=wire::id(entry["编号"]);
            }
        return result;
    };
    auto old=ids(p);
    Bytes button="_按钮1_被单击";
    auto code=p.files[file];
    code.replace(".子程序 _按钮1_被单击",".子程序 前置\n调试输出 (0)\n.子程序 _按钮1_被单击");
    p.files[file]=code;
    p.add("源码","源码/新增.ecc",".版本 2\n.程序集 其它\n.子程序 新增\n调试输出 (1)\n");
    auto inserted=roundtrip(p);
    test(inserted.files[file].indexOf(".子程序 前置")<inserted.files[file].indexOf(button),"按界面顺序还原源码");
    auto updated=ids(inserted);
    test(updated.size()==old.size()+2 && updated["_按钮1_被单击"]==old["_按钮1_被单击"] &&
         updated["前置"]!=old["_按钮1_被单击"],"插入子程序保留事件编号");
    inserted.files[file].replace(".子程序 前置\n输出调试文本 (0)\n","");
    auto removed=roundtrip(inserted);
    test(!ids(removed).contains("前置") && ids(removed)["_按钮1_被单击"]==old["_按钮1_被单击"],"删除子程序保留事件编号");
    test(run(removed,{"--ecc-test","--click=按钮1","--read=标签1.标题"})=="你好，易语言！\n","删除后事件正常运行");
    removed.files[file].replace(button,"普通子程序");
    auto renamed=roundtrip(removed);
    for(auto v:renamed.index["原格式"].toObject()["段序"].toArray()) {
        auto data=v.toObject();
        if(data["段"]==10) test(wire::bytes(data["内容"]).isEmpty(),"重命名后移除旧的事件绑定");
    }
}
void testLegacy() {
    auto folder=Str("installed/e/lib/krnln/samples/");
    if(!QFileInfo::exists(folder+"第一个程序.e")) return;
    auto p=e::open(folder+"第一个程序.e");
    auto src=p.paths("源码").first(),form=p.paths("窗口").first();
    p.files[src].replace("祖国，您好！","来自 UTF-8 的更长消息！");
    auto jsonForm=json(p.files[form]);
    jsonForm["宽度"]=520;
    auto controls=jsonForm["组件"].toArray();
    auto first=controls.first().toObject();
    first["标题"]="问候";controls[0]=first;jsonForm["组件"]=controls;
    p.files[form]=dump(jsonForm);
    auto raw=encodeLegacy(p,{});
    auto changed=decodeLegacy(raw,{});
    test(changed.files[src]==p.files[src] && json(changed.files[form])["宽度"]==520,"源码及窗口属性回写");
    test(json(changed.files[form])["组件"].toArray()[0].toObject()["标题"]=="问候","组件标题回写");
    test(run(changed,{"--ecc-test","--click=按钮1","--read=标签1.标题"})=="来自 UTF-8 的更长消息！\n","修改后的程序编译");
    auto flow=e::open(folder+"流程类命令.e");
    auto result=run(flow,{"--ecc-test","--click=按钮1","--read=画板1.内容"});
    test(result.contains("逆向变量循环演示: 1") && result.endsWith("子程序及返回命令演示: 4\n"),"原版流程示例");
    auto shapes=e::open("installed/e/samples/基本例程/面向对象编程.e");
    test(run(shapes,{"--ecc-test","--click=绘画按钮","--set=填充颜色选择器.颜色=255",
                     "--pixel=画板1,90,60","--pixel=画板1,11,11","--pixel=画板1,211,11"})==
        "255\n16777215\n255\n","原版基类数组、多态绘图及颜色事件");
    auto module=e::open("installed/e/ecom/模块_数制转换.ec");
    auto file=module.paths("源码").first();
    module.files[file].replace("模块_进制转换","模块_新转换");
    auto back=decodeLegacy(encodeLegacy(module,{}),libraryPath());
    test(back.files[file].contains("模块_新转换"),"原版易模块命令改名");
    auto lib=Library::load(libraryPath(),"krnln");
    test(lib.commands.size()==688 && lib.commands[52]=="赋值" && lib.eventIndex(11,"被单击")==0,"核心库命令和事件");
    auto resources=Project::create("资源",false);
    resources.files[resources.paths("源码").first()]=".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n返回 (取字节集长度 (#数据))\n";
    resources.add("资源","资源/数据.bin",Bytes("\0\1\2",3));
    resources.add("源码","源码/常量资源.ecc",".版本 2\n.图片 数据, “资源/数据.bin”\n");
    auto withResources=decodeLegacy(encodeLegacy(resources,libraryPath()),libraryPath());
    auto asset=withResources.paths("资源").first();
    withResources.files[asset].append("xyz");
    auto restored=decodeLegacy(encodeLegacy(withResources,{}),libraryPath());
    test(restored.files[asset]==Bytes("\0\1\2xyz",6),"资源独立替换");
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);logOut.setCodec("UTF-8");
    try {
        testLexer();logOut<<Str("词法与解析通过")<<Qt::endl;
        testProject();logOut<<Str("工程读写与校验通过")<<Qt::endl;
        testCode();testTypes();logOut<<Str("原生编译与运行通过")<<Qt::endl;
        testExamples();testEditIds();logOut<<Str("示例及模块通过")<<Qt::endl;
        testLegacy();logOut<<Str("原版编辑与转换通过")<<Qt::endl;
        return 0;
    } catch(const std::exception &ex) {logOut<<Str::fromUtf8(ex.what())<<Qt::endl;return 1;}
}
