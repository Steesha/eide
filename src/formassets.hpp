#pragma once
#include "project.hpp"
#include <QtEndian>

namespace e {
// Legacy controls have their own private settings record, sometimes split
// into hex fragments and resource files. Keep the same length-prefixed
// representation for the runtime compiler and the form designer.
template<class Load>
void restoreControlAttributes(Json &control,Load load) {
    constexpr int limit=256*1024*1024;
    const auto fragments=control.value("原格式").toObject().value("属性").toArray();
    Bytes raw;
    for(auto fragment:fragments) {
        if(fragment.isString()) {
            auto hex=fragment.toString();
            require(hex.size()/2<=limit-raw.size(),"组件属性数据过长 "+control["名称"].toString());
            raw+=Bytes::fromHex(hex.toLatin1());
        } else if(fragment.isObject()) {
            auto data=load(fragment.toObject()["资源"].toString());
            require(data.size()<=limit-raw.size()-4,"组件属性数据过长 "+control["名称"].toString());
            auto size=qToLittleEndian<quint32>(data.size());
            raw.append(reinterpret_cast<const char*>(&size),sizeof size);
            raw+=data;
        }
    }
    if(!raw.isEmpty()) control["原属性"]=Str::fromLatin1(raw.toBase64());
}
} // namespace e
