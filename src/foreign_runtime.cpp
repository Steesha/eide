#include "foreign_layout.hpp"
#include "rt_record.hpp"
#include <cstring>

namespace e::rt {
namespace {
using Layout=const std::uint32_t*;
using Slot=Array::Slot;

QByteArray bufferData(const Object *value,std::uint32_t kind) {
    return kind==abi::AnsiText?ansiBytes(value):bytes(value);
}
QByteArray makeBuffer(const Object *value,std::uint32_t kind) {
    auto data=bufferData(value,kind);
    if(size_t(data.size())>=abi::maxBytes) error("外部命令的缓冲区过大");
    data.append(char(0)); // detaches the writable copy from the source object
    return data;
}
void writeBuffer(Object *&dest,const QByteArray &data,std::uint32_t kind) {
    const auto old=bufferData(dest,kind);
    const int capacity=data.size()-1;
    if(old.size()==capacity && !std::memcmp(old.constData(),data.constData(),size_t(capacity))) return;
    const auto end=kind==abi::Bytes?capacity:data.indexOf(char(0));
    if(end<0) error("外部命令的文本成员缺少结束符");
    auto value=data.left(end);
    auto next=kind==abi::AnsiText?fromAnsi(value):new Text(std::move(value));
    release(dest);
    dest=next;
}
// A structure member is a native pointer, whereas a source string is a
// reference-counted object. Each field gets independent writable storage for
// the duration of the call. Never follow a pointer supplied by the callee.
struct Buffers {
    std::vector<QByteArray> fields;
    size_t next=0,total=0;
    void transferField(Slot &slot,std::uint32_t kind,char *dest,bool output) {
        char *pointer=nullptr;
        if(!output) {
            if(fields.size()>=abi::maxBytes/sizeof(QByteArray)) error("外部命令的缓冲区过多");
            fields.emplace_back();
            if(slot.object) {
                auto &data=fields.back();
                data=makeBuffer(slot.object,kind);
                total+=size_t(data.size());
                if(total>abi::maxBytes) error("外部命令的缓冲区过大");
                pointer=data.data();
            }
            std::memcpy(dest,&pointer,sizeof(pointer));
            return;
        }
        if(next>=fields.size()) error("外部命令的缓冲区数量不符");
        const auto &data=fields[next++];
        std::memcpy(&pointer,dest,sizeof(pointer));
        if(!pointer) {
            release(slot.object);
            slot.object=nullptr;
            return;
        }
        if(data.isNull() || pointer!=data.constData()) error("外部命令替换了结构成员的缓冲区地址");
        writeBuffer(slot.object,data,kind);
    }
};
void transfer(Slot &slot,Layout layout,char *bytes,bool output,Buffers &buffers) {
    switch(layout[abi::Kind]) {
    case abi::Scalar:
        if(output) {
            slot.value=0;
            std::memcpy(&slot.value,bytes,layout[abi::Size]);
        } else std::memcpy(bytes,&slot.value,layout[abi::Size]);
        break;
    case abi::Boolean: {
        i32 flag=0;
        if(output) {
            std::memcpy(&flag,bytes,sizeof(flag));
            slot.value=flag!=0;
        } else {
            flag=int(slot.value&1);
            std::memcpy(bytes,&flag,sizeof(flag));
        }
        break;
    }
    case abi::AnsiText:case abi::Utf8Text:case abi::Bytes:
        buffers.transferField(slot,layout[abi::Kind],bytes,output);
        break;
    case abi::Record: {
        auto record=static_cast<Record*>(slot.object);
        if(!record || record->fields.size()!=layout[abi::Count]) error("外部命令的数据类型成员不匹配");
        auto field=layout+abi::Header;
        for(auto &value:record->fields) {
            transfer(value,field,bytes+field[abi::Offset],output,buffers);
            field+=field[abi::Span];
        }
        break;
    }
    case abi::Array: {
        auto array=static_cast<Array*>(slot.object);
        auto element=layout+abi::Header;
        if(!array || array->data.size()*element[abi::Size]!=layout[abi::Size])
            error("外部命令的定长数组成员数与声明不符");
        for(auto &value:array->data) {
            transfer(value,element,bytes,output,buffers);
            bytes+=element[abi::Size];
        }
        break;
    }
    }
}

// Runtime objects contain managed slots, never a native struct. Marshal a
// separate aligned buffer per argument, preserving aliases within one call.
struct Argument {
    Object *source;
    Layout layout;
    size_t count;
    std::vector<i64> data;
    Buffers buffers;
    void copy(bool output) {
        auto bytes=reinterpret_cast<char*>(data.data());
        if(layout[abi::Kind]==abi::Array) {
            auto array=static_cast<Array*>(source);
            if(array->data.size()!=count) error("外部命令调用期间数组大小发生变化");
            auto element=layout+abi::Header;
            for(auto &value:array->data) {
                transfer(value,element,bytes,output,buffers);
                bytes+=element[abi::Size];
            }
        } else {
            Slot slot;
            slot.object=source;
            transfer(slot,layout,bytes,output,buffers);
        }
    }
};
struct Arguments final:Object {
    struct Output {Object **slot;std::uint32_t kind;QByteArray data;};
    std::vector<Argument> entries;
    std::vector<Output> outputs;
    ~Arguments() override {for(auto &arg:entries) release(arg.source);}
};
}
extern "C" Object *e_native_begin() {return new Arguments;}
extern "C" void *e_native_buffer(Object *context,Object **slot,std::uint32_t kind) {
    auto &outputs=static_cast<Arguments*>(context)->outputs;
    for(auto &o:outputs) if(o.slot==slot && o.kind==kind) return o.data.data();
    outputs.push_back({slot,kind,makeBuffer(*slot,kind)});
    return outputs.back().data.data();
}
extern "C" void *e_native_arg(Object *context,Object *object,Layout layout) {
    if(!object) return nullptr;
    auto &args=static_cast<Arguments*>(context)->entries;
    for(auto &arg:args) if(arg.source==object && arg.layout==layout) return arg.data.data();
    size_t count=1;
    auto width=layout[abi::Size];
    if(layout[abi::Kind]==abi::Array) {
        count=static_cast<Array*>(object)->data.size();
        width=layout[abi::Header+abi::Size];
    }
    if(!count) return nullptr;
    if(!width || count>abi::maxBytes/width) error("外部命令的参数过大");
    args.push_back({retain(object),layout,count,std::vector<i64>((count*width+7)/8),{}});
    args.back().copy(false);
    return args.back().data.data();
}
extern "C" void e_native_end(Object *context) {
    auto &args=*static_cast<Arguments*>(context);
    for(auto &arg:args.entries) arg.copy(true);
    for(auto &o:args.outputs) writeBuffer(*o.slot,o.data,o.kind);
}
} // namespace e::rt
