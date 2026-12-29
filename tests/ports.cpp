#include "port_test.hpp"
#include <QCoreApplication>
#include <QProcess>
#include <QTextStream>

namespace e::test {
namespace {
Str run(const Project &p,const Bytes &input) {
    BuildDirectory temp;
    require(temp.isValid(),"无法创建支持库测试目录");
    auto file=temp.filePath("port-test");
#ifdef Q_OS_WIN
    file+=".exe";
#endif
    build(p,file);
    QProcess child;
    child.setWorkingDirectory(temp.path());
    child.start(file,QStringList{});
    require(child.waitForStarted(),"启动支持库测试失败 "+child.errorString());
    if(!input.isEmpty()) require(child.write(input)==input.size(),"写入标准输入失败");
    child.closeWriteChannel();
    require(child.waitForFinished(30000),"运行支持库测试失败 "+child.errorString());
    const auto text=Str::fromUtf8(child.readAllStandardOutput()).replace("\r\n","\n");
    require(child.exitStatus()==QProcess::NormalExit && child.exitCode()==0,
            "支持库测试程序退出码 "+Str::number(child.exitCode())+"\n"+text+Str::fromUtf8(child.readAllStandardError()));
    return text;
}
}
void expectRun(const Str &libraries,const Str &body,const Str &expected,const Bytes &input) {
    auto p=Project::create(libraries,false);
    Str source=".版本 2\n";
    for(auto name:libraries.split(' ',Qt::SkipEmptyParts)) source+=".支持库 "+name+"\n";
    p.files[p.paths("源码").first()]=(source+".程序集 主程序\n.子程序 _启动子程序, 整数型\n"+body+"\n").toUtf8();
    expectProject(p,expected,input);
}
void expectNative(const Project &p,const Str &expected) {
    const auto actual=run(p,{});
    require(actual==expected,"源码支持库调用输出不符\n"+actual+"预期输出\n"+expected);
}
void expectProject(const Project &p,const Str &expected,const Bytes &input) {
    auto libraries=p.index["名称"].toString();
    auto check=[&](const Project &program,const Str &mode) {
        auto actual=run(program,input);
        require(actual==expected,libraries+" "+mode+"\n实际输出\n"+actual+"\n预期输出\n"+expected);
    };
    check(p,"原生调用");
    auto raw=encodeLegacy(p,{});
    auto restored=decodeLegacy(raw,{});
    require(encodeLegacy(restored,{})==raw,libraries+" 重新导出 .e 的内容不一致");
    check(restored,"原格式往返后调用");
}
void componentTests() {
    auto p=Project::create("非可视组件");
    const auto path=p.paths("窗口").first();
    auto form=json(p.files[path]);
    form["组件"]=List{Json{{"名称","压缩包1"},{"类型","ZIP压缩"},{"左边",4},{"顶边",6},{"宽度",32},{"高度",32}}};
    p.files[path]=dump(form);
    p.files[p.paths("源码").first()]=R"ecc(.版本 2
.支持库 eCompress
.程序集 窗口程序集1
.程序集变量 百分比, 整数型
.子程序 __启动窗口_创建完毕
调试输出 (压缩包1.字节集压缩 ({1,2,3}, “测试.zip”, “a.dat”), 百分比)
调试输出 (本窗口.压缩包1.解压 (“测试.zip”, “out”), 文件是否存在 (“out/a.dat”))
结束 ()
.子程序 _压缩包1_压缩进度, 逻辑型
.参数 新值, 整数型
百分比 ＝ 新值
返回 (真)
.子程序 _压缩包1_解压缩进度, 逻辑型
.参数 新值, 整数型
返回 (假)
)ecc";
    expectProject(p,"1 100\n0 假\n");
}
}

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    using namespace e;
    using namespace e::test;
    try {
        // Use an empty SDK directory to catch accidental dependencies on disk
        // installations, even when testing inside an Easy Language checkout.
        QTemporaryDir empty;
        require(empty.isValid(),"无法创建空支持库目录");
        qputenv("ECC_LIB",empty.path().toUtf8());
        qunsetenv("ECC_LIB_PATH");
        const QMap<Str,void(*)()> tests{
            {"structures",structuresTests},
            {"sqlite",sqliteTests},
            {"commobj",commobjTests},
            {"zip",zipTests},
            {"components",componentTests},
            {"bitmap",bitmapTests},
            {"console",consoleTests},
            {"imageconvert",imageconvertTests},
            {"cncnv",cncnvTests},
            {"edb",edbTests},
            {"ipc",ipcTests},
            {"threads",threadsTests},
            {"mysql",mysqlTests},
            {"grid",gridTests},
            {"chart",chartTests},
            {"logo",logoTests},
            {"iext6",iext6Tests},
            {"iext5",iext5Tests},
            {"eapi",eapiTests},
            {"support",supportTests},
            {"xmlrpc",xmlrpcTests},
            {"opengl",openglTests},
            {"drop",dropTests},
            {"directx",directxTests},
            {"xp",xpTests},
            {"shellex",shellexTests},
            {"figures",figuresTests},
            {"codeedit",codeeditTests},
            {"vectorframe",vectorframeTests},
            {"htmlview",htmlviewTests},
            {"xml",xmlTests},
        };
        auto names=app.arguments().mid(1);
        if(names.isEmpty()) names=tests.keys();
        for(const auto &name:names) {
            require(tests.contains(name),"未知测试 "+name);
            tests.value(name)();
            QTextStream(stdout)<<name<<QStringLiteral(" 通过")<<Qt::endl;
        }
    } catch(const std::exception &x) {
        QTextStream(stderr)<<Str::fromUtf8(x.what())<<Qt::endl;
        return 1;
    }
    return 0;
}
