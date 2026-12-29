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
    RuntimeSources() {
        QDir root(QCoreApplication::applicationDirPath()+"/support/runtime");
        if(!root.exists()) root=QDir(ECC_RUNTIME_ROOT);
        for(const auto &sub:QStringList{"platform","libs","."}) {
            QDir dir(root.filePath(sub));
            if(!dir.exists() || QFileInfo(dir.path()).isSymLink()) continue;
            auto filter=sub=="."?QStringList{"runtime.cpp"}:QStringList{"*.cpp","*.hpp"};
            for(const auto &file:dir.entryInfoList(filter,QDir::Files|QDir::Readable|QDir::NoSymLinks)) {
                if(file.size()>8*1024*1024 || file.fileName().endsWith("_catalog.cpp")) continue;
                QFile input(file.absoluteFilePath());
                if(!input.open(QIODevice::ReadOnly)) continue;
                const auto text=Str::fromUtf8(input.readAll());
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
    const auto port=lib.name.compare("krnln",Qt::CaseInsensitive)==0 &&
        !lib.guid.compare(database.guid,Qt::CaseInsensitive)?database:nativeLibrary(lib.name,lib.guid);
    if(!port.sourceProject.isEmpty() || port.unavailableCommands.contains(ordinal) ||
       port.commands.value(ordinal)!=lib.commands.value(ordinal)) return {};
    const auto symbol=port.nativeSymbols.value(ordinal);
    if(!symbol.startsWith("e_")) return {};
    return sources().symbols.value(symbol);
}
bool nativeSourceFile(const Str &file) {
    if(!file.endsWith(".cpp") && !file.endsWith(".hpp")) return false;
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
    auto match=definitionPattern().match(source,start,QRegularExpression::NormalMatch,
                                         QRegularExpression::AnchoredMatchOption);
    return match.hasMatch() && match.captured(1)==symbol;
}
} // namespace e::ide
