#include "project.hpp"
#include "compiler.hpp"
#include "dependencies.hpp"
#include "lexer.hpp"
#include <QProcess>
#include <QCoreApplication>
#include <QDirIterator>
#include <QTextStream>
#include <QFileInfo>
#include <QTemporaryDir>
#include <cstdio>

namespace {
using namespace e;
QTextStream out(stdout);
QTextStream err(stderr);
int verify(const Str &path,bool disk) {
    QStringList inputs;
    if(QFileInfo(path).isDir()) {
        QDirIterator it(path,QDir::Files,QDirIterator::Subdirectories);
        while(it.hasNext()) {
            auto f=it.next();
            auto ext=QFileInfo(f).suffix().toLower();
            if(ext=="e" || ext=="ec") inputs<<f;
        }
        inputs.sort();
    } else inputs<<path;
    require(!inputs.isEmpty(),"没有找到 .e 或 .ec 文件");
    int ok=0,e=0,ec=0;
    Stats total;
    for(auto &f:inputs) {
        try {
            auto raw=readFile(f);
            Stats n;
            auto libs=libraryPath(f);
            auto project=decodeLegacy(raw,libs,&n);
            Bytes b;
            if(disk) {
                QTemporaryDir temp;
                require(temp.isValid(),"无法创建临时工程目录");
                auto file=temp.filePath("工程.eproj");
                project.write(file);
                auto independent=Project::read(file);
                b=encodeLegacy(independent,{});
            } else {
                project.index=json(dump(project.index));
                b=encodeLegacy(project,libs);
            }
            if(b!=raw) {
                int pos=0;
                while(pos<b.size() && pos<raw.size() && b[pos]==raw[pos]) ++pos;
                int diff=0;
                for(int j=pos;j<qMin(b.size(),raw.size());++j) if(b[j]!=raw[j]) ++diff;
                err<<f<<Str("  首个差异 0x")<<hex(pos)<<"  "<<raw.size()<<Str(" → ")<<b.size()<<Str("  差异 ")<<diff;
                int shown=0;
                for(int j=pos;j<qMin(b.size(),raw.size()) && shown<10;++j) if(b[j]!=raw[j]) {
                    ++shown; err<<"  "<<hex(j)<<" "<<raw.mid(j,1).toHex()<<"/"<<b.mid(j,1).toHex();
                }
                err<<Qt::endl;
                continue;
            }
            if(project.index["类型"]=="易模块") ++ec; else ++e;
            ++ok;
            total.interfaceUnits+=n.interfaceUnits;
            total.interfaceMethods+=n.interfaceMethods;
            total.units+=n.units;
            total.methods+=n.methods;
            total.windows+=n.windows;
            total.controls+=n.controls;
            total.resources+=n.resources;
            total.statements+=n.statements;
            total.undecoded+=n.undecoded;
            total.preserved+=n.preserved;
            if(inputs.size()==1) out<<f<<Str("  逐字节相同")<<Qt::endl;
        } catch(const Error &x) {err<<f<<"  "<<x.message<<Qt::endl;}
    }
    out<<Str("逐字节相同 ")<<ok<<"/"<<inputs.size()<<"  .e "<<e<<"  .ec "<<ec<<Qt::endl
       <<total.summary()<<Qt::endl;
    return ok==inputs.size()?0:1;
}
void usage() {
    out<<Str("易语言工具链 · ECC\n")
       <<Str("  ecc new     <工程.eproj> [--console|--module]\n")
       <<Str("  ecc import  <程序.e|模块.ec> <工程.eproj>\n")
       <<Str("  ecc export  <工程.eproj|源码.ecc> <程序.e|模块.ec>\n")
       <<Str("  ecc inspect <工程或源码>\n")
       <<Str("  ecc targets <工程或源码>\n")
       <<Str("  ecc inputs  <工程或源码> [--json]\n")
       <<Str("  ecc cmake   <工程.eproj>\n")
       <<Str("  ecc toolchain --json\n")
       <<Str("  ecc add     <工程.eproj> <内置库名|支持库.fne|包装库.npk|模块.ec>\n")
       <<Str("  ecc source  <工程或源码>\n")
       <<Str("  ecc tokens  <工程或源码> [--json]\n")
       <<Str("  ecc verify  <文件或目录> [--disk]\n")
       <<Str("  ecc library <支持库.fne|包装库.npk> [--types|--json]\n")
       <<Str("  ecc check   <工程或源码>\n")
       <<Str("  ecc ir      <工程或源码> [输出.ll]\n")
       <<Str("  ecc object  <工程或源码> <程序.o> [--debug] [--module 模块.ec] [--replace-output]\n")
       <<Str("  ecc build   <工程或源码> <可执行文件> [--debug]\n")
       <<Str("  ecc run     <工程或源码> [运行参数...]\n");
}
int run(QStringList args) {
    if(args.size()<2 || args[1]=="--help") {usage();return 0;}
    Str cmd=args[1],path=args.value(2),dest=args.value(3);
    if(cmd=="toolchain") {
        auto kit=toolchain(true);
        out<<Str::fromUtf8(dump({{"runtime",kit.runtime},{"libraries",List::fromStringList(kit.libraries)},
                                  {"rpath",kit.rpath},{"platform",hostPlatform()},
                                  {"architecture",QSysInfo::buildCpuArchitecture()},{"bits",int(sizeof(void*)*8)}}));
        return 0;
    }
    require(!path.isEmpty(),"请指定输入文件或工程目录");
    if(cmd=="verify") return verify(path,args.contains("--disk"));
    if(cmd=="library") {
        auto lib=Library::fromFile(path);
        if(args.contains("--json")) {
            QSet<Str> names;
            for(auto &list:{lib.commands,lib.constants,lib.types}) for(auto &name:list) names.insert(name);
            for(auto &list:lib.props) for(auto &name:list) names.insert(name);
            names.remove("");
            auto spec=lib.references(names);
            spec["名称"]=lib.name;
            spec["标识"]=lib.guid;
            spec["说明"]=lib.caption;
            spec["版本"]=Str("%1.%2").arg(lib.major).arg(lib.minor);
            Json properties,events;
            for(auto it=lib.propTypes.cbegin();it!=lib.propTypes.cend();++it)
                properties[Str::number(it.key())]=List::fromStringList(it.value());
            for(auto it=lib.eventSignatures.cbegin();it!=lib.eventSignatures.cend();++it) {
                Json types;
                for(auto s=it->cbegin();s!=it->cend();++s)
                    types[s.key()]=Json{{"返回",s->result},{"参数",List::fromStringList(s->args)}};
                events[Str::number(it.key())]=types;
            }
            spec["属性类型"]=properties;
            spec["事件原型"]=events;
            out<<Str::fromUtf8(dump(spec));
            return 0;
        }
        out<<lib.caption<<" "<<lib.major<<"."<<lib.minor<<"  "<<lib.guid<<Qt::endl;
        out<<lib.types.size()<<Str(" 个类型  ")<<lib.commands.size()<<Str(" 个命令  ")<<lib.constants.size()<<Str(" 个常量\n");
        if(args.contains("--types")) {
            for(int i=0;i<lib.types.size();++i) {
                out<<(i+1)<<"\t"<<lib.types[i]<<"\t"<<lib.members.value(i+1).size()<<"\t"
                   <<lib.props.value(i+1).join(" ")<<"\t"<<lib.events.value(i+1).join(" ")<<"\n";
            }
        } else for(int i=0;i<lib.commands.size();++i) out<<i<<"\t"<<lib.commands[i]<<"\n";
        return 0;
    }
    if(cmd=="new") {
        require(args.size()<=4 && (dest.isEmpty() || dest=="--console" || dest=="--module"),
                "新建工程可选择 --console 或 --module");
        auto name=QFileInfo(path).completeBaseName();
        auto p=dest=="--module"?Project::createModule(name):Project::create(name,dest!="--console");
        p.write(path);
        out<<Str("已创建 ")<<path<<Qt::endl;
        return 0;
    }
    Stats stats;
    auto p=e::open(path,&stats);
    if(cmd=="cmake") {
        require(args.size()==3,"用法  ecc cmake 工程.eproj");
        out<<Str("已创建 ")<<p.writeCMake(path)<<Qt::endl;
        return 0;
    }
    if(cmd=="inputs") {
        auto inputs=Dependencies::inspect(p).inputs(p,path);
        if(args.contains("--json"))
            out<<Str::fromUtf8(dump({{"inputs",List::fromStringList(inputs)},
                                     {"kind",p.index["类型"]=="易模块"?"module":"program"}}));
        else out<<inputs.join("\n")<<Qt::endl;
        return 0;
    }
    auto checkOutput=[&](bool managed) {
        if(!QFileInfo::exists(dest)) return;
        require(managed && args.mid(4).contains("--replace-output"),"输出文件已存在 "+dest);
        for(auto &input:Dependencies::inspect(p).inputs(p,path))
            require(QFileInfo(dest)!=QFileInfo(input),"输出文件与工程输入冲突 "+dest);
    };
    if(cmd=="targets" || cmd=="deps") {
        auto deps=Dependencies::inspect(p);
        out<<deps.summary()<<Qt::endl;
        return !deps.nativeTargets().isEmpty()?0:1;
    }
    if(cmd=="add") {
        require(path.endsWith(".eproj",Qt::CaseInsensitive),"请指定 .eproj 工程");
        if(dest.endsWith(".ec",Qt::CaseInsensitive)) Dependencies::addModule(p,dest);
        else if(dest.endsWith(".fne",Qt::CaseInsensitive) || dest.endsWith(".npk",Qt::CaseInsensitive)) Dependencies::addLibrary(p,dest);
        else Dependencies::addNativeLibrary(p,dest);
        p.write(path,true);
        out<<Dependencies::inspect(p).summary()<<Qt::endl;
        return 0;
    }
    if(cmd=="tokens") {
        bool invalid=false;
        for(auto &file:p.editableSources()) {
            auto bytes=p.files.value(file);
            auto source=utf8(bytes);
            if(bytes.startsWith("\xef\xbb\xbf")) source.prepend(QChar(0xfeff));
            Lexer lexer(source);
            if(!args.contains("--json")) out<<file<<"\n";
            for(;;) {
                auto t=lexer.next();
                auto kind=Token::kindName(t.kind);
                if(args.contains("--json")) {
                    Json obj{{"file",file},{"kind",kind},{"raw",t.raw},{"spelling",t.spelling},
                             {"line",t.line},{"column",t.column},{"offset",t.offset},{"length",t.length},
                             {"byteOffset",t.byteOffset},{"byteLength",t.byteLength}};
                    out<<Str::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact))<<"\n";
                } else {
                    auto literal=QJsonDocument(List{t.raw}).toJson(QJsonDocument::Compact);
                    out<<t.line<<":"<<t.column<<"\t"<<kind<<"\t"<<Str::fromUtf8(literal.mid(1,literal.size()-2));
                    if(t.raw!=t.spelling) out<<Str(" → ")<<t.spelling;
                    out<<"\n";
                }
                if(t.kind==TokenKind::End) break;
                if(t.kind==TokenKind::Invalid) invalid=true;
            }
        }
        return invalid?1:0;
    } else if(cmd=="check") {
        compile(p,Output::Check);
        out<<Str("LLVM 校验通过")<<Qt::endl;
    } else if(cmd=="ir" || cmd=="object" || cmd=="build") {
        // CMake module targets can live outside the source tree. Bind
        // their freshly built files for this invocation only.
        if(cmd=="object") for(int i=4;i<args.size();++i) {
            if(args[i]!="--module") continue;
            auto file=args.value(++i);
            require(!file.isEmpty(),"--module 需要 .ec 文件");
            auto deps=Dependencies::inspect(p);
            auto name=QFileInfo(file).fileName();
            bool bound=false;
            for(int j=0;j<deps.items.size();++j) {
                auto &d=deps.items[j];
                if(d.kind!=DependencyKind::Module || !d.owner.isEmpty()) continue;
                auto filename=Str(d.requested).replace('\\','/').section('/',-1);
                if(filename.startsWith('$')) filename.remove(0,1);
                if(filename.compare(name,Qt::CaseInsensitive)!=0) continue;
                deps.locate(p,j,file);bound=true;break;
            }
            if(!bound) Dependencies::addModule(p,file);
        }
        bool debug=args.mid(3).contains("--debug");
        if(dest=="--debug") dest=args.value(4);
        if(cmd=="ir" && dest.isEmpty()) out<<Str::fromUtf8(compile(p,Output::IR,debug));
        else {
            if(dest=="-o") dest=args.value(4);
            require(!dest.isEmpty(),"请指定输出路径");
            auto ext=QFileInfo(dest).suffix().toLower();
            checkOutput(cmd=="object" && (ext=="o" || ext=="obj"));
            if(cmd=="build") build(p,dest,debug);
            else saveFile(dest,compile(p,cmd=="ir"?Output::IR:Output::Object,debug));
            out<<Str("已生成 ")<<dest<<Qt::endl;
        }
    } else if(cmd=="run") {
        BuildDirectory temp;
        require(temp.isValid(),"临时目录不可用");
#ifdef Q_OS_WIN
        auto exe=temp.filePath("app.exe");
#else
        auto exe=temp.filePath("app");
#endif
        build(p,exe);
        QProcess process;
        process.setProcessChannelMode(QProcess::ForwardedChannels);
        process.setInputChannelMode(QProcess::ForwardedInputChannel);
        auto env=QProcessEnvironment::systemEnvironment();
        env.insert("ECC_RUN_DIRECTORY",QFileInfo(path).absolutePath());
        process.setProcessEnvironment(env);
        process.start(exe,args.mid(3));
        if(!process.waitForStarted() || !process.waitForFinished(-1) || process.exitStatus()!=QProcess::NormalExit)
            fail("程序运行失败 "+process.errorString());
        return process.exitCode();
    } else if(cmd=="inspect" || cmd=="source") {
        if(cmd=="inspect") {
            out<<p.index["名称"].toString()<<"  "<<p.index["类型"].toString()<<Qt::endl;
            if(stats.units || stats.windows) out<<stats.summary()<<Qt::endl;
            for(auto entry:p.index["模块"].toArray()) {
                auto ref=entry.toObject();
                out<<Str("引用易模块    ")<<ref["名称"].toString()<<"    "<<ref["路径"].toString(entry.toString())<<Qt::endl;
            }
            for(Str key:{"支持库","源码","窗口","资源"}) {
                auto list=key=="资源"?p.localResources():key=="源码"?p.editableSources():p.paths(key);
                for(auto &name:list) out<<name<<"  "<<p.files[name].size()<<'\n';
            }
        } else {
            for(auto &src:p.editableSources()) out<<utf8(p.files[src]);
        }
    } else if(cmd=="import") {
        require(path.endsWith(".e",Qt::CaseInsensitive)||path.endsWith(".ec",Qt::CaseInsensitive),"只能导入 .e 或 .ec 文件");
        p.write(dest);
        out<<stats.summary()<<Str("\n已生成 ")<<dest<<Qt::endl;
    } else if(cmd=="export") {
        if(path.endsWith(".ecc",Qt::CaseInsensitive) && dest.endsWith(".ec",Qt::CaseInsensitive))
            p.index["类型"]="易模块";
        auto ext=p.index["类型"]=="易模块"?".ec":".e";
        require(dest.endsWith(ext,Qt::CaseInsensitive),Str("目标文件扩展名必须为 ")+ext);
        checkOutput(ext==Str(".ec"));
        auto data=encodeLegacy(p,libraryPath(path));
        saveFile(dest,data);
        out<<Str("已导出 ")<<dest<<Qt::endl;
    } else {usage();return 2;}
    return 0;
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    out.setCodec("UTF-8");err.setCodec("UTF-8");
    try {return run(app.arguments());}
    catch(const std::exception &x) {err<<QString::fromUtf8(x.what())<<Qt::endl;return 1;}
}
