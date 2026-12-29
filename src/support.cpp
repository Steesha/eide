#include "support.hpp"
#include "libs/catalog.hpp"
#include "preprocessor.hpp"
#include <QCoreApplication>
#include <QRegularExpression>
#include <functional>

namespace e {
bool isSupport(const Project &p) {return p.index["类型"]=="支持库";}

Str supportPrefix(const Str &name) {
    // Export a stable, portable symbol without relying on the toolchain's
    // handling of non-ASCII object names. Never accept a symbol from a file.
    return "ecc_lib_v1_"+Str::fromLatin1(name.toCaseFolded().toUtf8().toHex())+"_";
}
namespace {
Id publicType(const Library &lib,const QMap<int,Str> &receivers,const Line &line,bool result) {
    auto spelling=line.fields.value(1);
    if(result && spelling.endsWith("[]")) {
        spelling.chop(2);
        if(spelling.isEmpty()) line.error("返回数组需要指定成员类型");
    }
    if(spelling.isEmpty()) return result?0:basicId("整数型");
    if(spelling=="字体") return 0x10004;
    auto record=lib.types.indexOf(spelling)+1;
    if(lib.nativeRecords.contains(record) || lib.enums.contains(record)) return Id(record);
    for(auto it=receivers.cbegin();it!=receivers.cend();++it)
        if(it.value()==spelling) return Id(it.key());
    auto id=basicId(spelling);
    if(id==~Id(0) || (id==0x80000006 && result) || !id)
        line.error("支持库公开接口需要基本类型、字体或公开数据类型，当前类型为 "+spelling);
    return id;
}
QJsonValue literalConstant(const Line &line) {
    const auto value=expression(line.fields.value(1));
    if(value.kind==Expr::String) return value.text;
    if(value.kind==Expr::Boolean) return value.text=="真";
    bool valid=false;
    double number=line.fields.value(1).toDouble(&valid);
    if(valid && qIsFinite(number)) return number;
    line.error("支持库的公开常量需要数值、逻辑值或文本");
}
QStringList readList(const Json &index,const Str &key) {
    require(!index.contains(key) || index[key].isArray(),key+" 必须是数组");
    QStringList result;
    for(auto entry:index[key].toArray()) {
        auto path=entry.toString().trimmed();
        require(!path.isEmpty(),key+" 不能有空白项");
        result.append(path);
    }
    return result;
}
}

Library sourceInterface(const Project &p,const Str &entry) {
    require(isSupport(p),"需要支持库工程 "+entry);
    require(p.paths("窗口").isEmpty(),"支持库工程不支持启动窗口");
    Library lib;
    lib.sourceProject=entry;
    lib.name=p.index["名称"].toString().trimmed();
    require(!lib.name.isEmpty() && lib.name.size()<=128 && safeName(lib.name)==lib.name &&
            !lib.name.contains(QRegularExpression("[,，\\s]")),"支持库名称无效 "+lib.name);
    lib.caption=p.index["说明"].toString(lib.name);
    lib.guid=p.index["标识"].toString("ecc-"+Str::fromLatin1(lib.name.toCaseFolded().toUtf8().toHex()));
    const auto version=p.index["库版本"].toString("1.0").split('.');
    bool major=false,minor=false;
    lib.major=version.value(0).toInt(&major);
    lib.minor=version.value(1).toInt(&minor);
    require(version.size()==2 && major && minor && lib.major>=0 && lib.minor>=0,
            "支持库版本应为 主版本.次版本");
    lib.categories<<lib.caption;
    const auto ordinals=p.index["命令编号"].toObject();
    const auto aliases=p.index["英文名"].toObject();
    const auto defaults=p.index["默认值"].toObject();
    const auto labels=p.index["参数名"].toObject();
    const auto flexible=p.index["值或数组"].toObject();
    const auto intCallbacks=p.index["整数回调"].toObject();
    const auto selectors=p.index["名称或索引"].toObject();
    const auto objectTypes=p.index["对象类型"].toObject();
    auto methods=p.index["成员命令"].toObject();
    require(!p.index.contains("枚举") || p.index["枚举"].isArray(),"枚举必须为数组");
    for(auto value:p.index["枚举"].toArray()) {
        auto type=value.toObject();
        int id=type["编号"].toInt();
        auto name=type["名称"].toString();
        require(id>0 && id<=65535 && !name.isEmpty() && lib.types.value(id-1).isEmpty() &&
                !lib.types.contains(name,Qt::CaseInsensitive),"支持库枚举类型或编号无效 "+name);
        while(lib.types.size()<id) lib.types<<Str{};
        lib.types[id-1]=name;
        if(type["英文名"].isString()) lib.typeEnglish[id-1]=type["英文名"].toString();
        for(auto member:type["成员"].toArray()) {
            const auto pair=member.toArray();
            auto field=pair.at(0).toString();
            require(pair.size()==2 && !field.isEmpty() && (!lib.enums[id].contains(field) || type["保留同名成员"].toBool()) &&
                    pair[1].isDouble() && pair[1].toDouble()==pair[1].toInt(),"枚举成员无效 "+name+"."+field);
            lib.enums[id][field]=pair[1].toInt();
            lib.enumOrder[id]<<field;
        }
        require(!lib.enumOrder.value(id).isEmpty(),"枚举缺少成员 "+name);
    }
    auto variadic=readList(p.index,"可变参数");
    auto extensions=readList(p.index,"扩展命令");
    QSet<int> reserved;
    for(auto it=ordinals.constBegin();it!=ordinals.constEnd();++it) {
        int ordinal=it.value().toInt(-1);
        require(ordinal>=0 && ordinal<65536 && !reserved.contains(ordinal),"命令编号无效或重复 "+it.key());
        reserved.insert(ordinal);
    }
    const auto source=Source::parse(p);
    const auto typeIds=p.index["类型编号"].toObject();
    const auto typeAliases=p.index["类型英文名"].toObject();
    const auto memberAliases=p.index["成员英文名"].toObject();
    const auto constantAliases=p.index["常量英文名"].toObject();
    // Only constructors registered by the platform layer are callable.
    // A source project may wrap such a type but cannot supply a C symbol.
    QMap<int,Str> receivers;
    if(!objectTypes.isEmpty()) {
        static const auto platform=catalog::platformLibrary();
        for(auto it=objectTypes.begin();it!=objectTypes.end();++it) {
            const auto type=it.value().toObject();
            const auto name=it.key();
            auto id=type["编号"].toInt();
            auto actual=type["平台类型"].toString();
            auto factory=platform.nativeTypes.value(platform.types.indexOf(actual)+1);
            require(id>0 && id<=65535 && !name.isEmpty() && !factory.isEmpty() &&
                    lib.types.value(id-1).isEmpty() && !lib.types.contains(name,Qt::CaseInsensitive),
                    "支持库对象名称、编号或平台类型无效 "+name);
            while(lib.types.size()<id) lib.types<<Str{};
            lib.types[id-1]=name;
            lib.nativeTypes[id]=factory;
            require(!receivers.values().contains(actual),"平台对象类型重复 "+actual);
            receivers[id]=actual;
            int platformId=platform.types.indexOf(actual)+1;
            if(type["组件"].toBool()) lib.nativeComponents.insert(id);
            for(const auto &event:type["事件"].toArray()) {
                auto declaration=event.toObject();
                auto label=declaration["名称"].toString();
                require(!label.isEmpty() && !lib.events[id].contains(label,Qt::CaseInsensitive),
                        "对象事件名称无效或重复 "+name);
                Library::Signature signature;
                signature.result=declaration["返回"].toString();
                signature.args=readList(declaration,"参数");
                lib.eventSignatures[id][label]=signature;
                lib.events[id].append(label);
            }
            // The property implementation and write permissions come only
            // from the trusted platform object behind this wrapper.
            lib.props[id]=platform.props.value(platformId);
            lib.propTypes[id]=platform.propTypes.value(platformId);
            lib.writableProperties[id]=platform.writableProperties.value(platformId);
            auto propAliases=memberAliases.value(name).toObject();
            for(auto field=propAliases.begin();field!=propAliases.end();++field)
                if(lib.props[id].contains(field.key())) lib.memberEnglish[id][field.key()]=field->toString();
            if(typeAliases.contains(name)) lib.typeEnglish[id-1]=typeAliases.value(name).toString();
        }
    }
    for(auto it=lib.enums.cbegin();it!=lib.enums.cend();++it) {
        auto labels=memberAliases.value(lib.types.value(it.key()-1)).toObject();
        for(auto field=labels.begin();field!=labels.end();++field)
            if(it->contains(field.key())) lib.memberEnglish[it.key()][field.key()]=field->toString();
    }
    int current=0;
    for(const auto &line:source.declarations) {
        if(line.directive!="成员") current=0;
        if(line.directive=="数据类型" && line.fields.value(1).contains("公开")) {
            auto name=line.name();
            current=typeIds.value(name).toInt(lib.types.size()+1);
            if(name.isEmpty() || lib.types.contains(name,Qt::CaseInsensitive) || current<=0 ||
                current>65535 || !lib.types.value(current-1).isEmpty()) line.error("公开数据类型名称或编号重复 "+name);
            while(lib.types.size()<current) lib.types<<Str{};
            lib.types[current-1]=name;
            lib.nativeRecords.insert(current);
            if(typeAliases.contains(name)) lib.typeEnglish[current-1]=typeAliases.value(name).toString();
        } else if(line.directive=="成员" && current) {
            const auto name=line.name();
            auto type=line.fields.value(1);
            if(type.isEmpty()) type="整数型";
            if(basicId(type)==~Id(0) || type=="子程序指针" || !line.fields.value(2).isEmpty() ||
               !line.fields.value(3).isEmpty()) line.error("公开支持库数据类型仅支持基本类型的值成员 "+name);
            if(lib.props[current].contains(name,Qt::CaseInsensitive)) line.error("公开成员重名 "+name);
            lib.props[current]<<name;
            lib.propTypes[current]<<type;
            auto aliases=memberAliases.value(lib.types.at(current-1)).toObject();
            if(aliases.contains(name)) lib.memberEnglish[current][name]=aliases[name].toString();
        }
    }
    auto abiType=[&](Id id) {
        Str encoded=hex(id);
        if(receivers.contains(int(id))) encoded+="o"+Str::fromLatin1(receivers[int(id)].toUtf8().toHex());
        if(lib.nativeRecords.contains(int(id))) {
            // A caller compiled against an older record must not link to
            // a routine whose field count or slot types no longer agree.
            for(auto &type:lib.propTypes.value(int(id))) encoded+="r"+hex(basicId(type));
        }
        return encoded;
    };
    QSet<Str> names,publicNames;
    int next=0;
    for(const auto &unit:source.units) {
        if(unit.head.directive=="类") continue;
        for(const auto &method:unit.methods) {
            const auto &head=method.head;
            if(!head.fields.value(2).contains("公开")) continue;
            auto name=method.name();
            if(name.isEmpty() || names.contains(name.toCaseFolded())) head.error("重复或空白的公开支持库命令 "+name);
            names.insert(name.toCaseFolded());
            int i=ordinals.value(name).toInt(-1);
            if(i<0) {
                while(reserved.contains(next)) ++next;
                i=next++;
            }
            if(i>=65536) head.error("支持库命令数量过多");
            while(lib.commands.size()<=i) {lib.commands<<Str{};lib.help<<Str{};lib.group<<0;}
            lib.sourceCommands[name]=i;
            const auto mapped=methods.contains(name);
            auto exposed=mapped?methods.take(name).toString():name;
            if(exposed.isEmpty() || publicNames.contains(exposed.toCaseFolded()))
                head.error("公开命令名称重复或空白 "+exposed);
            publicNames.insert(exposed.toCaseFolded());
            int skip=0,owner=0;
            if(mapped) {
                const auto path=exposed.split('.');
                owner=lib.types.indexOf(path.value(0))+1;
                if(path.size()!=2 || path.at(1).isEmpty() || !receivers.contains(owner))
                    head.error("成员命令应指定有效对象类型和方法名 "+exposed);
                if(method.params.isEmpty() || method.params.first().fields.value(1)!=receivers[owner] ||
                   !method.params.first().fields.value(2).isEmpty())
                    head.error("成员命令需要首个参数为 "+receivers[owner]+" 的实例 "+exposed);
                skip=1;
                lib.sourceOwners[i]=owner;
                lib.members[owner].append(i);
            }
            lib.commands[i]=mapped?exposed.section('.',1):exposed;
            lib.group[i]=mapped?-1:1;
            lib.help[i]=head.fields.value(3);
            if(extensions.removeAll(name)) lib.extensionCommands.insert(exposed.toCaseFolded());
            Library::Signature sig;
            sig.abi.emplace();
            sig.abi->result=publicType(lib,receivers,head,true);
            sig.result=head.fields.value(1);
            if(sig.result.endsWith("[]")) sig.abi->flags|=64;
            if(receivers.contains(int(sig.abi->result)))
                sig.result=lib.types.value(int(sig.abi->result)-1)+((sig.abi->flags&64)?"[]":"");
            auto initial=defaults.value(name).toObject();
            // Some original SDK labels start with digits (e.g. 3DS文件名).
            // Preserve them in signature help without changing source identifiers.
            auto params=labels.value(name).toObject();
            for(auto it=params.begin();it!=params.end();++it) {
                bool valid=false;
                int n=it.key().toInt(&valid);
                auto label=it->toString();
                if(!valid || n<0 || n>=method.params.size()-skip || it.key()!=Str::number(n) ||
                   label.isEmpty() || label.contains(QRegularExpression("[,，\\s\\[\\]]")))
                    head.error("参数名或下标无效 "+it.key());
            }
            auto slotsFor=[&](const Json &rules,const Str &kind) {
                const auto row=rules.value(name);
                auto indices=row.toArray();
                if(rules.contains(name) && !row.isArray()) head.error(kind+" 应为参数下标数组");
                for(auto value:indices) {
                    int n=value.toInt(-1);
                    if(n<0 || n>=method.params.size()-skip) head.error(kind+" 参数下标越界");
                }
                return indices;
            };
            auto wrapped=slotsFor(flexible,"值或数组");
            auto callbacks=slotsFor(intCallbacks,"整数回调");
            auto choices=slotsFor(selectors,"名称或索引");
            sig.english=aliases.value(name).toString();
            sig.variadic=variadic.removeAll(name)>0;
            if(sig.variadic) sig.abi->flags|=32;
            for(int n=0;n<method.params.size()-skip;++n) {
                const auto &param=method.params[n+skip];
                auto options=param.fields.value(2);
                Id flags=(options.contains("参考")?4:0)|(options.contains("可空")?2:0)|(options.contains("数组")?32:0);
                auto t=publicType(lib,receivers,param,false);
                if(wrapped.contains(n)) {
                    if(!(flags&32)) param.error("值或数组下标应对应一个数组参数");
                    flags|=64;
                }
                if(t==0x80000006 && (flags&~catalog::optional)) param.error("子程序回调需要值参数");
                if(callbacks.contains(n)) {
                    if(t!=0x80000006) param.error("整数回调需要子程序指针参数");
                    flags|=catalog::integerCallback;
                }
                if(choices.contains(n)) {
                    if(t!=catalog::string || (flags&~catalog::optional)) param.error("名称或索引需要文本型值参数");
                    t=0x80000000;
                }
                sig.abi->parameters.append({t,flags});
                Str text=params.value(Str::number(n)).toString(param.name())+" "+(t==0x80000000?Str("通用型"):t==0x10004?Str("字体"):t<65536?lib.types.value(int(t)-1):basicType(t));
                if((flags&4) && !(flags&64)) text+=" 参考";
                if((flags&32) && !(flags&64) && !(sig.variadic && n==method.params.size()-skip-1)) text+=" 数组";
                if(flags&2) text="["+text+"]";
                sig.args.append(text);
            }
            for(auto it=initial.begin();it!=initial.end();++it) {
                bool ok=false;
                int n=it.key().toInt(&ok);
                if(!ok || n<0 || n>=sig.args.size() || !(sig.abi->parameters.at(n).flags&2) ||
                   !(it->isBool() || it->isDouble() || it->isString()))
                    head.error("默认值的下标须对应可空参数 "+it.key());
                sig.defaults[n]=it.value();
            }
            if(sig.variadic && (sig.abi->parameters.isEmpty() || sig.abi->parameters.last().flags!=32))
                head.error("可变参数命令应以必填的非参考数组参数结尾");
            lib.signatures.insert(i,sig);
            // Include the public type signature to turn a stale or incompatible
            // CMake archive into a link error instead of an unsafe ABI mismatch.
            Str suffix=abiType(sig.abi->result)+Str::number(sig.abi->flags,16);
            if(owner) suffix+="_self"+Str::fromLatin1(receivers[owner].toUtf8().toHex());
            for(auto &arg:sig.abi->parameters) suffix+="_"+abiType(arg.type)+Str::number(arg.flags,16);
            lib.nativeSymbols[i]=supportPrefix(lib.name)+Str::fromLatin1(name.toCaseFolded().toUtf8().toHex())+"_"+suffix;
            lib.implementations[i]={QDir(p.root).absoluteFilePath(head.file),head.number};
        }
    }
    for(auto &line:source.declarations) {
        if(line.directive!="常量" || !line.fields.value(2).contains("公开")) continue;
        if(lib.constants.contains(line.name(),Qt::CaseInsensitive)) line.error("公开常量重名 "+line.name());
        if(constantAliases.contains(line.name())) lib.constantEnglish[lib.constants.size()]=constantAliases.value(line.name()).toString();
        lib.constants<<line.name();
        lib.constantValues[line.name()]=literalConstant(line);
    }
    require(methods.isEmpty(),"找不到成员命令 "+methods.keys().join("、"));
    require(variadic.isEmpty() && extensions.isEmpty(),"找不到公开命令 "+(variadic+extensions).join("、"));
    require(!names.isEmpty() || !lib.constants.isEmpty(),"支持库没有公开命令或常量 "+lib.name);
    return lib;
}

Library loadSupport(const Str &entry,const MacroTarget &target) {
    auto file=QFileInfo(entry);
    require(file.isFile() && entry.endsWith(".eproj",Qt::CaseInsensitive),"找不到源码支持库工程 "+entry);
    const auto path=file.canonicalFilePath();
    return sourceInterface(preprocess(Project::read(path),target),path);
}

QStringList sourceProjects(const Project &p,bool transitive) {
    QStringList result;
    QSet<Str> pending,done;
    QMap<Str,Str> names;
    std::function<void(const Project &)> visit=[&](const Project &parent) {
        for(const auto &project:readList(parent.index,"源码支持库")) {
            auto file=QFileInfo(QDir(parent.root),project);
            require(file.isFile() && project.endsWith(".eproj",Qt::CaseInsensitive),"找不到源码支持库 "+file.absoluteFilePath());
            auto path=file.canonicalFilePath();
            if(done.contains(path)) continue;
            require(pending.size()<32 && done.size()<512 && !pending.contains(path),"源码支持库循环引用或嵌套过深 "+path);
            auto child=Project::read(path);
            require(isSupport(child),"需要支持库工程 "+path);
            auto name=child.index["名称"].toString().toCaseFolded();
            require(!names.contains(name) || names[name]==path,"存在同名的源码支持库 "+name);
            names[name]=path;
            pending.insert(path);
            if(transitive) visit(child);
            pending.remove(path);
            done.insert(path);
            result<<path;
        }
    };
    visit(p);
    return result;
}
void addSupport(Project &p,const Str &path) {
    auto file=QFileInfo(path).canonicalFilePath();
    loadSupport(file,MacroTarget::host());
    for(const auto &existing:sourceProjects(p)) if(existing==file) return;
    auto references=p.index.value("源码支持库").toArray();
    references.append(p.root.isEmpty()?file:QDir(p.root).relativeFilePath(file));
    auto candidate=p;
    candidate.index["源码支持库"]=references;
    sourceProjects(candidate,true);
    p.index["源码支持库"]=references;
}

void addBundledSupport(QVector<Library> &ports) {
    // Resolve only the source projects packaged by this build, never an
    // arbitrary project or .fne in the working directory.
    const auto base=QCoreApplication::applicationDirPath();
    for(const auto &name:Str(ECC_SUPPORT_NAMES).split(',',Qt::SkipEmptyParts)) {
        auto relative=name+"/"+name+".eproj";
        auto file=QDir(base+"/support").absoluteFilePath(relative);
        if(!QFileInfo::exists(file)) file=QDir(ECC_SUPPORT_ROOT).absoluteFilePath(relative);
        if(!QFileInfo::exists(file)) continue;
        auto lib=loadSupport(file,MacroTarget::host());
        require(lib.name==name,"内置支持库名称不匹配 "+file);
        ports.append(std::move(lib));
    }
}
} // namespace e
