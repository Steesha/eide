#include "project.hpp"
#include <QCoreApplication>
#include <QDateTime>
#include <QProcess>
#include <QTextStream>

using namespace e;
namespace {
#ifdef Q_OS_WIN
const Str exe=".exe";
#else
const Str exe;
#endif
void integration(const QStringList &args) {
    BuildDirectory temp;
    require(temp.isValid(),"无法创建测试目录");
    auto root=temp.filePath("易语言 CMake");
    auto project=root+"/示例 程序.eproj";
    auto kit=QCoreApplication::applicationDirPath(),ecc=kit+"/ecc"+exe;
    auto cmake=args.at(1),generator=args.at(2);
    auto run=[&](const Str &tool,const QStringList &argv,bool success=true) {
        QProcess process;
        process.setWorkingDirectory(root);
        process.setProcessChannelMode(QProcess::MergedChannels);
        process.start(tool,argv);
        require(process.waitForStarted() && process.waitForFinished(90000),"无法执行 "+tool+"  "+process.errorString());
        auto output=Str::fromUtf8(process.readAll()).replace("\r\n","\n");
        require(process.exitStatus()==QProcess::NormalExit && (process.exitCode()==0)==success,
                tool+" "+argv.join(" ")+"  退出码 "+Str::number(process.exitCode())+"\n"+output);
        return output;
    };
    auto p=Project::read("examples/循环求和/循环求和.eproj");
    p.add("资源","资源/数字.bin","12");
    p.write(project);
    auto lists=root+"/CMakeLists.txt";
    run(ecc,{"cmake",project});
    auto initial=readFile(lists);
    run(ecc,{"cmake",project},false);
    require(initial==readFile(lists) && !initial.contains(kit.toUtf8()),"CMakeLists.txt 需可移植且不能覆盖");
    auto configure=[&] {
        run(cmake,{"-S",root,"-B","out","-G",generator,"-DEasyLanguage_DIR="+kit,"-DCMAKE_BUILD_TYPE=Release"});
    };
    auto build=[&](Str target="app_ecc_path",Str config="Release",bool success=true) {
        return run(cmake,{"--build","out","--config",config,"--target",target},success);
    };
    auto program=[&](const Str &output,Str name="示例 程序") {
        for(auto &line:output.split('\n')) if(line.trimmed().startsWith("ECC_RUN=")) {
            auto path=line.trimmed().mid(8);
            if(QFileInfo(path).isFile() && QFileInfo(path).fileName()==name+exe) return path;
        }
        fail("无法取得 CMake 产物\n"+output);
    };
    configure();
    auto path=program(build());
    require(run(path,{})=="合计为 28\n","CMake 可执行程序");
    auto stamp=[&]{return QFileInfo(path).lastModified();};
    auto last=stamp();
    require(program(build())==path && stamp()==last,"无更改时重复链接");
    auto changed=[&](Str what) {
        auto output=build();
        require(stamp()>last,what+" 更新未触发编译\n"+output);
        last=stamp();
    };
    p.files["资源/数字.bin"]="34";
    p.write(project,true);
    changed("资源");
    p.files["支持库/krnln.elib"]+="\n";
    p.write(project,true);
    changed("支持库");
    p.files["源码/程序集1.ecc"].replace("合计为 ","结果 ");
    p.write(project,true);
    changed("源码");
    require(run(path,{})=="结果 28\n","新源码未生效");
    p.add("源码","源码/新文件.ecc",".版本 2\n.程序集 其他\n");
    p.write(project,true);
    changed("项目清单");
    p.files["源码/新文件.ecc"]+="' 追踪新成员\n";
    p.write(project,true);
    changed("新增源码");
    auto mod=Project::createModule("我的模块");
    auto source=mod.paths("源码").first();
    auto module=root+"/模块/我的模块.eproj";
    mod.files[source]=".版本 2\n.程序集 工具\n.子程序 取值, 整数型, 公开\n返回 (72)\n";
    mod.write(module);
    auto client=Project::create("调用",false);
    client.files[client.paths("源码").first()]=".版本 2\n.程序集 调用\n.子程序 _启动子程序, 整数型\n标准输出 (, 到文本 (取值 ()))\n返回 (0)\n";
    client.write(root+"/调用/调用.eproj");
    saveFile(lists,initial+R"cmake(
easy_add_module(mathlib PROJECT "模块/我的模块.eproj" OUTPUT_NAME "我的模块")
easy_add_executable(client PROJECT "调用/调用.eproj" MODULES mathlib)
add_library(auxiliary INTERFACE)
target_link_libraries(client PRIVATE auxiliary)
enable_testing()
add_test(NAME sample COMMAND client)
)cmake");
    auto clientExe=program(build("client_ecc_path"),"client");
    require(run(clientExe,{})=="72","编译出的 .ec 应直接供同一工程的目标使用");
    mod.files[source].replace("72","83");
    mod.write(module,true);
    build("client_ecc_path");
    require(run(clientExe,{})=="83" && stamp()==last,"易模块增量重编影响范围不正确");
    require(!Project::read(root+"/调用/调用.eproj").index.contains("模块"),"构建不得改写源工程");
    if(generator.contains("Multi-Config") || generator.startsWith("Visual Studio") || generator=="Xcode") {
        auto debug=program(build("app_ecc_path","Debug"));
        require(debug!=path && run(debug,{})=="结果 28\n","多配置生成器应分别构建 Debug 和 Release");
    }
    p.files["源码/程序集1.ecc"].replace("返回 (0)","返回 (不存在的变量)");
    p.write(project,true);
    build("app","Release",false);
    require(stamp()==last,"构建失败不得覆盖可执行文件");
    p.files["源码/程序集1.ecc"].replace("不存在的变量","0");
    p.write(project,true);
    changed("修复编译错误");
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    try {
        integration(app.arguments());
        QTextStream(stdout)<<"CMake 工程、模块、增量编译与错误恢复通过"<<Qt::endl;
    } catch(const std::exception &x) {
        QTextStream(stderr)<<Str::fromUtf8(x.what())<<Qt::endl;
        return 1;
    }
}
