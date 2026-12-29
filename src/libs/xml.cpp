#include "../rt_array.hpp"

using namespace e::rt;

namespace {
// The original wildcard matcher addresses GB18030 bytes, including for '?'.
bool wildcard(const QByteArray &pattern,const QByteArray &value) {
    int p=0,v=0,star=-1,restart=0;
    while(v<value.size()) {
        if(p<pattern.size() && pattern[p]=='*') {
            star=p++;
            restart=v;
        } else if(p<pattern.size() && (pattern[p]=='?' || pattern[p]==value[v])) {
            ++p;
            ++v;
        } else if(star>=0) {
            p=star+1;
            v=++restart;
        } else return false;
    }
    while(p<pattern.size() && pattern[p]=='*') ++p;
    return p==pattern.size();
}

struct Selector {
    QString name;
    QByteArray pattern;
    int index=0;
    explicit Selector(const QString &part,bool batch=false):name(part) {
        if(part.startsWith('@')) {
            bool ok;
            index=part.midRef(1).toInt(&ok);
            if(!ok || index<1) index=-1;
        } else if(batch && (part.contains('*') || part.contains('?'))) {
            pattern=ansi(part);
        }
    }
    bool matches(const QString &candidate,int position) const {
        if(index) return index==position;
        if(!pattern.isEmpty()) return wildcard(pattern,ansi(candidate));
        return name==candidate;
    }
};

struct Attribute {QString name,value;};
struct Node {
    QString name,value;
    bool cdata=false;
    QVector<Attribute> attributes;
    QVector<Node> children;

    int attribute(const QString &key) const {
        Selector selector(key);
        for(int i=0;i<attributes.size();++i)
            if(selector.matches(attributes[i].name,i+1)) return i;
        return -1;
    }
    void set(const QString &s,bool useCdata=false) {
        value=s;
        cdata=useCdata;
    }
};

// Keep nesting bounded for recursive serialization and destruction.
constexpr int maxDepth=512;
struct Tree: NativeObject {
    Node root;
    Tree *clone() const override {return new Tree(*this);}
    bool valid() const {return !root.name.isEmpty();}

    QVector<Node*> select(const QStringList &path,bool batch) {
        if(!valid() || path.isEmpty() || !Selector(path.first(),batch).matches(root.name,1)) return {};
        QVector<Node*> current{&root};
        for(int depth=1;depth<path.size() && !current.isEmpty();++depth) {
            Selector part(path.at(depth),batch);
            QVector<Node*> next;
            for(auto parent:current) {
                auto &children=parent->children;
                if(part.index) {
                    if(part.index>0 && part.index<=children.size()) next<<&children[part.index-1];
                } else {
                    for(auto &child:children) if(part.matches(child.name,0)) {
                        next<<&child;
                        if(!batch) break;
                    }
                }
            }
            current=std::move(next);
        }
        return current;
    }
    Node *lookup(Object *path,bool *ok=nullptr) {
        auto node=select(str(path).split('/'),false).value(0);
        if(ok) *ok=node!=nullptr;
        return node;
    }
    bool remove(Object *path,bool batch) {
        auto parts=str(path).split('/');
        if(!valid() || parts.size()<2) return false;
        Selector last(parts.takeLast(),batch);
        for(auto parent:select(parts,batch)) {
            auto &children=parent->children;
            int kept=0;
            for(int i=0;i<children.size();++i) {
                if(last.matches(children[i].name,i+1)) {
                    if(!batch) {
                        children.removeAt(i);
                        return true;
                    }
                } else {
                    if(i!=kept) children[kept]=std::move(children[i]);
                    ++kept;
                }
            }
            children.resize(kept);
        }
        return batch;
    }
};

QString decodeXml(const QByteArray &data) {
    auto codec=QTextCodec::codecForUtfText(data,nullptr);
    if(!codec) {
        static const QRegularExpression encoding(R"(^<\?xml\b[^?]*\bencoding\s*=\s*['"]([\w.-]+)['"])");
        auto match=encoding.match(QString::fromLatin1(data.left(1024)));
        if(match.hasMatch()) codec=QTextCodec::codecForName(match.captured(1).toLatin1());
    }
    auto utf8=QTextCodec::codecForName("UTF-8");
    if(!codec) codec=utf8;
    QTextCodec::ConverterState state;
    auto source=codec->toUnicode(data.constData(),data.size(),&state);
    if(!state.invalidChars && !state.remainingChars) return source;
    // EXMLParser's encoding argument changes only the declaration. Old files
    // may still carry GB18030 bytes despite a UTF-8 declaration.
    if(codec!=utf8) return {};
    QTextCodec::ConverterState fallback;
    source=QTextCodec::codecForName("GB18030")->toUnicode(data.constData(),data.size(),&fallback);
    return fallback.invalidChars || fallback.remainingChars?QString{}:source;
}

bool parse(Node &root,const QByteArray &data) {
    QXmlStreamReader reader(decodeXml(data));
    reader.setNamespaceProcessing(false);
    reader.setEntityExpansionLimit(0);
    QVector<Node*> stack;
    while(!reader.atEnd()) {
        auto token=reader.readNext();
        if(token==QXmlStreamReader::DTD || token==QXmlStreamReader::EntityReference) return false;
        if(reader.isStartElement()) {
            if(stack.size()>=maxDepth) return false;
            Node *node=&root;
            if(!stack.isEmpty()) {
                auto &children=stack.last()->children;
                children.append(Node{});
                node=&children.last();
            }
            node->name=reader.qualifiedName().toString();
            for(const auto &attr:reader.attributes())
                node->attributes.append({attr.qualifiedName().toString(),attr.value().toString()});
            stack<<node;
        } else if(reader.isEndElement()) {
            stack.removeLast();
        } else if(reader.isCharacters() && !stack.isEmpty()) {
            auto &node=*stack.last();
            // XML树 stores a single leading value. Text between or after
            // child elements has no field in the original data model.
            if(!node.children.isEmpty()) continue;
            node.value+=reader.text();
            node.cdata|=reader.isCDATA();
        }
    }
    return !reader.hasError() && !root.name.isEmpty() && stack.isEmpty();
}

struct Writer {
    QString output,newline,indent;
    void write(const Node &node,int depth) {
        output+=newline+indent.repeated(depth)+'<'+node.name;
        for(const auto &attr:node.attributes)
            output+=' '+attr.name+"=\""+attr.value.toHtmlEscaped()+'"';
        if(node.children.isEmpty() && node.value.isEmpty() && !node.cdata) {
            output+="/>";
            return;
        }
        output+='>';
        if(node.cdata) {
            auto content=node.value;
            output+="<![CDATA["+content.replace("]]>","]]]]><![CDATA[>")+"]]>";
        } else output+=node.value.toHtmlEscaped();
        for(const auto &child:node.children) write(child,depth+1);
        if(!node.children.isEmpty()) output+=newline+indent.repeated(depth);
        output+="</"+node.name+'>';
    }
};

QByteArray serialize(Tree *tree,Object *encoding,Object *newline,Object *indent) {
    if(!tree->valid()) return {};
    auto charset=encoding?str(encoding):"gb18030";
    Writer writer{"<?xml version=\"1.0\" encoding=\""+charset.toHtmlEscaped()+"\"?>",
                  newline?str(newline):"\r\n",indent?str(indent):"\t"};
    writer.write(tree->root,0);
    return ansi(writer.output);
}

void fill(Array *result,const QStringList &items) {
    i32 size=items.size();
    result->resize(false,1,&size);
    for(int i=0;i<size;++i) result->data[i].object=text(items.at(i));
}

bool names(Tree *tree,Object *path,Array *result,bool attributes) {
    auto node=tree->lookup(path);
    QStringList items;
    if(node) {
        if(attributes) for(const auto &a:node->attributes) items<<a.name;
        else for(const auto &child:node->children) items<<child.name;
    }
    fill(result,items);
    return node!=nullptr;
}

bool readAttr(Tree *tree,Object *path,Object *attribute,QString &result) {
    auto node=tree->lookup(path);
    int i=node?node->attribute(str(attribute)):-1;
    if(i<0) return false;
    result=node->attributes.at(i).value;
    return true;
}
} // namespace

extern "C" {
Object *e_xml_new() {return new Tree;}

i32 e_xml_create(Tree *tree,Object *name) {
    tree->root=Node{};
    tree->root.name=str(name);
    return tree->valid();
}

i32 e_xml_load(Tree *tree,Object *source,i32 binary) {
    tree->root=Node{};
    QByteArray data;
    if(binary) data=bytes(source);
    else {
        QFile file(str(source));
        if(!file.open(QIODevice::ReadOnly)) return false;
        data=file.readAll();
        if(file.error()!=QFile::NoError) return false;
    }
    Node root;
    if(!parse(root,data)) return false;
    tree->root=std::move(root);
    return true;
}

i32 e_xml_save(Tree *tree,Object *name,Object *encoding,Object *newline,Object *indent) {
    auto data=serialize(tree,encoding,newline,indent);
    if(data.isEmpty()) return false;
    QSaveFile file(str(name));
    return file.open(QIODevice::WriteOnly) && file.write(data)==data.size() && file.commit();
}

void e_xml_clear(Tree *tree) {tree->root=Node{};}

i32 e_xml_get_root(Tree *tree,Object **result) {
    replace(result,tree->root.name);
    return tree->valid();
}

i32 e_xml_get_count(Tree *tree,Object *path,i32 *result) {
    auto node=tree->lookup(path);
    *result=node?node->children.size():0;
    return node!=nullptr;
}

i32 e_xml_get_children(Tree *tree,Object *path,Array *result) {
    return names(tree,path,result,false);
}

i32 e_xml_get_value(Tree *tree,Object *path,Object **result) {
    auto node=tree->lookup(path);
    replace(result,node?node->value:QString{});
    return node!=nullptr;
}

i32 e_xml_get_binary(Tree *tree,Object *path,Object **result) {
    auto node=tree->lookup(path);
    auto encoded=node?ansi(node->value):QByteArray{};
    // Legacy decoding accepts incomplete four-byte groups and reports
    // success for an existing node even if the text is not valid Base64.
    while(encoded.size()%4) encoded+='A';
    for(auto &c:encoded) {
        if((c>='A' && c<='Z') || (c>='a' && c<='z') || (c>='0' && c<='9') ||
           c=='+' || c=='/' || c=='=') continue;
        c='A';
    }
    release(*result);
    *result=new Text(QByteArray::fromBase64(encoded));
    return node!=nullptr;
}

i32 e_xml_get_attrs(Tree *tree,Object *path,Array *result) {
    return names(tree,path,result,true);
}

i32 e_xml_get_attr(Tree *tree,Object *path,Object *attribute,Object **result) {
    QString value;
    bool success=readAttr(tree,path,attribute,value);
    replace(result,value);
    return success;
}

i32 e_xml_insert(Tree *tree,Object *path,Object *name,Object *value,i32 cdata) {
    auto parent=tree->lookup(path);
    if(!parent || str(path).count('/')+1>=maxDepth) return false;
    Node node;
    node.name=str(name);
    if(node.name.isEmpty()) return false;
    node.set(str(value),cdata);
    parent->children.append(std::move(node));
    return true;
}

i32 e_xml_insert_attr(Tree *tree,Object *path,Object *name,Object *value) {
    auto node=tree->lookup(path);
    auto key=str(name);
    if(!node || key.isEmpty() || node->attribute(key)>=0) return false;
    node->attributes.append({key,str(value)});
    return true;
}

i32 e_xml_remove(Tree *tree,Object *path) {return tree->remove(path,false);}

i32 e_xml_remove_attr(Tree *tree,Object *path,Object *attribute) {
    auto node=tree->lookup(path);
    int i=node?node->attribute(str(attribute)):-1;
    if(i<0) return false;
    node->attributes.removeAt(i);
    return true;
}

i32 e_xml_rename(Tree *tree,Object *path,Object *name) {
    auto node=tree->lookup(path);
    auto key=str(name);
    if(!node || key.isEmpty()) return false;
    node->name=key;
    return true;
}

i32 e_xml_set(Tree *tree,Object *path,Object *value,i32 cdata) {
    auto node=tree->lookup(path);
    if(!node) return false;
    node->set(str(value),cdata);
    return true;
}

i32 e_xml_set_binary(Tree *tree,Object *path,Object *value) {
    auto node=tree->lookup(path);
    if(!node) return false;
    node->set(QString::fromLatin1(bytes(value).toBase64()));
    return true;
}

i32 e_xml_rename_attr(Tree *tree,Object *path,Object *attribute,Object *name) {
    auto node=tree->lookup(path);
    auto key=str(name);
    int i=node?node->attribute(str(attribute)):-1;
    if(i<0 || key.isEmpty()) return false;
    int existing=node->attribute(key);
    if(existing>=0 && existing!=i) return false;
    node->attributes[i].name=key;
    return true;
}

i32 e_xml_set_attr(Tree *tree,Object *path,Object *attribute,Object *value) {
    auto node=tree->lookup(path);
    int i=node?node->attribute(str(attribute)):-1;
    if(i<0) return false;
    node->attributes[i].value=str(value);
    return true;
}

i32 e_xml_remove_all(Tree *tree,Object *path) {return tree->remove(path,true);}

i32 e_xml_get_all(Tree *tree,Object *path,Array *result) {
    QStringList items;
    for(auto node:tree->select(str(path).split('/'),true)) items<<node->value;
    fill(result,items);
    return tree->valid();
}

i32 e_xml_set_all(Tree *tree,Object *path,Object *value,i32 cdata) {
    const auto replacement=str(value);
    for(auto node:tree->select(str(path).split('/'),true)) node->set(replacement,cdata);
    return tree->valid();
}

i32 e_xml_wildcard(Object *pattern,Object *value) {
    return wildcard(ansi(str(pattern)),ansi(str(value)));
}

Object *e_xml_root(Tree *tree,bool *ok) {
    if(ok) *ok=tree->valid();
    return text(tree->root.name);
}

i32 e_xml_count(Tree *tree,Object *path,bool *ok) {
    auto node=tree->lookup(path,ok);
    return node?node->children.size():0;
}

Object *e_xml_children(Tree *tree,Object *path,bool *ok) {
    auto result=new Array(true);
    bool success=names(tree,path,result,false);
    if(ok) *ok=success;
    return result;
}

Object *e_xml_value(Tree *tree,Object *path,bool *ok) {
    auto node=tree->lookup(path,ok);
    return text(node?node->value:QString{});
}

Object *e_xml_binary(Tree *tree,Object *path,bool *ok) {
    Object *result=nullptr;
    bool success=e_xml_get_binary(tree,path,&result);
    if(ok) *ok=success;
    return result;
}

i32 e_xml_attr_count(Tree *tree,Object *path,bool *ok) {
    auto node=tree->lookup(path,ok);
    return node?node->attributes.size():0;
}

Object *e_xml_attrs(Tree *tree,Object *path,bool *ok) {
    auto result=new Array(true);
    bool success=names(tree,path,result,true);
    if(ok) *ok=success;
    return result;
}

Object *e_xml_attr(Tree *tree,Object *path,Object *attribute,bool *ok) {
    QString result;
    bool success=readAttr(tree,path,attribute,result);
    if(ok) *ok=success;
    return text(result);
}

Object *e_xml_data(Tree *tree,Object *encoding,bool *ok,Object *newline,Object *indent) {
    auto data=serialize(tree,encoding,newline,indent);
    if(ok) *ok=!data.isEmpty();
    return new Text(std::move(data));
}

Object *e_xml_name(Tree *tree,Object *path,bool *ok) {
    auto node=tree->lookup(path,ok);
    return text(node?node->name:QString{});
}
} // extern "C"
