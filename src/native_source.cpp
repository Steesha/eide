#include "native_source.hpp"
#include "libs/catalog.hpp"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QRegularExpression>

namespace e::ide {
namespace {
const QRegularExpression &definitionPattern() {
    // Match a C entry point's definition, excluding prototypes, calls,
    // macros and references in the catalog. The argument list may span lines.
    static const QRegularExpression re(
        R"rx(^[ \t]*(?:extern[ \t]+"C"[ \t]+)?(?:inline[ \t]+)?(?:const[ \t]+)?[A-Za-z_][A-Za-z_0-9:]*[ \t*&]+(e_[a-zA-Z_0-9]+)[ \t]*\([^{};]*\)\s*(?:noexcept\s*)?\{)rx",
        QRegularExpression::MultilineOption);
    return re;
}
struct RuntimeSources {
    QHash<Str,NativeDefinition> symbols;
    QSet<Str> files;
    QHash<Str,Str> anchors;
    // Qt components route many methods through one switch. Index its actual
    // branches by the original command number. Only runtime units that use
    // SDK ordinals directly belong here (e.g. drawing uses remapped numbers).
    void indexDispatch(const QFileInfo &file,const Str &source) {
        static const QHash<Str,Str> units{
            {"accordion","iext3"},{"advancedtabs","iext3"},{"items","iext"},{"extra","iext"},
            {"richedit","iext2"},{"animation","iext2"},{"iext5","iext5"},
            {"grid","eGrid"},{"codeedit","CodeStyleEdit"},{"figures","Figures"},
            {"jedi","jedi"},{"vclbase","vclbase"},{"htmlview","HtmlView"},
            {"logo","ELogoPanel"},{"vectorframe","EVectorAFrame"},{"oa","eOALib"},
            {"capture","twain"},{"extmenu","ExtMenu"},{"script","script"},
            {"datasource","krnln"},{"lists","krnln"},{"files","krnln"},{"printer","krnln"}
        };
        const auto lib=units.value(file.baseName());
        if(lib.isEmpty() || file.suffix()!="cpp") return;
        // Ignore comments, strings, nested switches on other values, and
        // cases belonging to unrelated functions in the same source file.
        static const QRegularExpression tokens(
            R"rx(//[^\n]*|/\*[\s\S]*?\*/|"(?:\\.|[^"\\])*"|'(?:\\.|[^'\\])*'|\bswitch\s*\(\s*(op)\s*\)\s*\{|[{}]|\bcase\s+(\d+)\s*:|^[ \t]*(?:else\s+)?if\s*\(\s*op\s*==\s*(\d+)\s*\))rx",
            QRegularExpression::MultilineOption);
        auto matches=tokens.globalMatch(source);
        const auto path=QDir::cleanPath(file.absoluteFilePath());
        int offset=0,line=1,depth=0;
        QVector<int> switches;
        QHash<int,int> guards,cases;
        while(matches.hasNext()) {
            auto token=matches.next();
            if(token.capturedStart(1)>=0) {switches.append(++depth);continue;}
            if(token.capturedLength()==1) {
                if(source.at(token.capturedStart())=='{') ++depth;
                else {
                    if(!switches.isEmpty() && switches.last()==depth) switches.removeLast();
                    --depth;
                }
                continue;
            }
            bool label=token.capturedStart(2)>=0;
            if(label?(switches.isEmpty() || switches.last()!=depth):
                     (token.capturedStart(3)<0 || !switches.isEmpty())) continue;
            const int start=token.capturedStart();
            line+=source.midRef(offset,start-offset).count('\n');
            offset=start;
            int ordinal=token.captured(label?2:3).toInt();
            auto &table=label?cases:guards;
            table[ordinal]=table.contains(ordinal)?0:line;
        }
        for(auto it=cases.cbegin();it!=cases.cend();++it) guards[it.key()]=it.value();
        if(guards.isEmpty()) return;
        auto lines=source.split('\n');
        for(auto it=guards.cbegin();it!=guards.cend();++it) {
            if(!it.value()) continue;
            auto symbol=lib+" ["+Str::number(it.key())+"]";
            if(symbols.contains(symbol)) {symbols[symbol]={};continue;}
            symbols.insert(symbol,{path,symbol,it.value()});
            anchors.insert(symbol,lines.at(it.value()-1).trimmed());
            files.insert(path);
        }
    }
    RuntimeSources() {
        QDir root(QCoreApplication::applicationDirPath()+"/support/runtime");
        if(!root.exists()) root=QDir(ECC_RUNTIME_ROOT);
        for(const auto &sub:QStringList{"platform","libs","."}) {
            QDir dir(root.filePath(sub));
            if(!dir.exists() || QFileInfo(dir.path()).isSymLink()) continue;
            auto filter=sub=="."?QStringList{"runtime.cpp"}:QStringList{"*.cpp","scene_shader.hpp","*.mm"};
            for(const auto &file:dir.entryInfoList(filter,QDir::Files|QDir::Readable|QDir::NoSymLinks)) {
                if(file.size()>8*1024*1024 || file.fileName().endsWith("_catalog.cpp")) continue;
                QFile input(file.absoluteFilePath());
                if(!input.open(QIODevice::ReadOnly)) continue;
                const auto text=Str::fromUtf8(input.readAll());
                indexDispatch(file,text);
                auto matches=definitionPattern().globalMatch(text);
                int offset=0,line=1;
                while(matches.hasNext()) {
                    auto match=matches.next();
                    auto name=match.captured(1);
                    int start=match.capturedStart(1);
                    line+=text.midRef(offset,start-offset).count('\n');
                    offset=start;
                    // Multiple platform-specific definitions are ambiguous.
                    // Do not silently send the reader to a different target.
                    if(symbols.contains(name)) {symbols[name]={};continue;}
                    auto path=QDir::cleanPath(file.absoluteFilePath());
                    symbols.insert(name,{path,name,line});
                    files.insert(path);
                }
            }
        }
    }
};
const RuntimeSources &sources() {
    static const RuntimeSources index;
    return index;
}
}
NativeDefinition nativeDefinition(const Library &lib,int ordinal) {
    if(!lib.sourceProject.isEmpty() || lib.name.isEmpty() || ordinal<0) return {};
    // Only the compiled-in ABI catalog is trusted. In particular an .elib
    // with the correct ordinal but a different command name cannot redirect.
    static const auto database=catalog::wedbLibrary();
    bool core=!lib.name.compare("krnln",Qt::CaseInsensitive) && !lib.guid.compare(database.guid,Qt::CaseInsensitive);
    static const auto sdk=Library::load({},"krnln");
    const auto port=core?sdk:nativeLibrary(lib.name,lib.guid);
    if(!port.sourceProject.isEmpty() || port.unavailableCommands.contains(ordinal) ||
       port.commands.value(ordinal)!=lib.commands.value(ordinal)) return {};
    if(port.commands.value(ordinal).isEmpty()) return {};
    auto symbol=(core?database:port).nativeSymbols.value(ordinal);
    if(core && symbol.isEmpty()) {
        static const QHash<int,Str> handlers{
            {156,"e_open"},{157,"e_open"},{165,"e_stream_read"},{166,"e_stream_write"},{167,"e_stream_read"},
            {168,"e_stream_write"},{169,"e_stream_read"},{170,"e_stream_write"},
            {171,"e_stream_value"},{172,"e_stream_value"},
            {418,"e_stream_insert"},{419,"e_stream_insert"},{420,"e_stream_insert"},{421,"e_stream_remove"},
            {450,"e_tray_icon"},{451,"e_popup"},{565,"e_platform_version"},{674,"e_platform_version"}
        };
        symbol=handlers.value(ordinal);
    }
    if(symbol.isEmpty()) symbol=port.name+" ["+Str::number(ordinal)+"]";
    else if(!symbol.startsWith("e_")) return {};
    return sources().symbols.value(symbol);
}
bool nativeSourceFile(const Str &file) {
    if(!file.endsWith(".cpp") && !file.endsWith(".hpp") && !file.endsWith(".mm")) return false;
    return sources().files.contains(file) && QFileInfo(file).isFile() && !QFileInfo(file).isSymLink();
}
bool nativeDefinitionMatches(const Str &file,const Str &source,const Str &symbol,int line) {
    const auto def=sources().symbols.value(symbol);
    if(def.line!=line || def.file!=file || line<1 || !nativeSourceFile(file)) return false;
    int start=0;
    for(int n=1;n<line;++n) {
        auto next=source.indexOf('\n',start);
        if(next<0) return false;
        start=next+1;
    }
    auto anchor=sources().anchors.constFind(symbol);
    if(anchor!=sources().anchors.cend()) {
        auto end=source.indexOf('\n',start);
        return source.mid(start,end<0?-1:end-start).trimmed()==*anchor;
    }
    auto match=definitionPattern().match(source,start,QRegularExpression::NormalMatch,
                                         QRegularExpression::AnchoredMatchOption);
    return match.hasMatch() && match.captured(1)==symbol;
}
} // namespace e::ide
