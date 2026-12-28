#include "fonts.hpp"
#include "animation.hpp"
#include "drawing.hpp"
#include <QtEndian>

namespace e::rt {
QByteArray encodeFont(const Object *data) {
    auto record=dynamic_cast<const Record*>(data);
    if(!record || record->fields.size()!=7) error("需要字体数据");
    auto &f=record->fields;
    auto n=[&](int i){return int(f[i].value);};
    QByteArray result(60,0);
    auto set=[&](int offset,int v){qToLittleEndian<qint32>(v,result.data()+offset);};
    set(0,-qRound(qBound(0,n(5),768)*96./72.));
    set(8,n(0));set(12,n(0));set(16,n(1)?700:400);
    result[20]=char(n(2)!=0);result[21]=char(n(4)!=0);result[22]=char(n(3)!=0);
    result[23]=char(134);
    auto name=str(f[6].object).left(31);
    while(ansi(name).size()>31) name.chop(1);
    auto family=ansi(name);
    result.replace(28,family.size(),family);
    return result;
}
Object *controlFont(QWidget *target) {
    if(!target) error("此组件没有字体");
    auto data=animationBytes(target,"字体").value_or(target->property("_ecc_font").toByteArray());
    static const char kinds[7]={0,0,0,0,0,0,1};
    auto record=new Record(7,kinds,nullptr,0,nullptr);
    auto &f=record->fields;
    auto baseline=target->font();
    if(data.size()==60) {
        auto integer=[&](int i){return qFromLittleEndian<qint32>(data.constData()+i);};
        f[0].value=integer(8);
        f[1].value=integer(16)>=600;f[2].value=data.at(20)!=0;
        f[3].value=data.at(22)!=0;f[4].value=data.at(21)!=0;
        f[5].value=qRound(qAbs(qBound(-1024,integer(0),1024))*72./96.);
        f[6].object=text(decode(data.mid(28,32).split(0).first()));
    } else {
        f[1].value=baseline.bold();f[2].value=baseline.italic();
        f[3].value=baseline.strikeOut();f[4].value=baseline.underline();
        f[5].value=baseline.pointSize()>0?baseline.pointSize():qRound(baseline.pixelSize()*72./96.);
        f[6].object=text(baseline.family());
    }
    return record;
}
void setControlFont(QWidget *target,Object *data) {
    if(!target) error("此组件没有字体");
    auto raw=encodeFont(data);
    target->setProperty("_ecc_font",raw);
    target->setFont(logFont(raw,target->font()));
    writeAnimation(target,"字体",raw);
    target->update();
}
} // namespace e::rt
