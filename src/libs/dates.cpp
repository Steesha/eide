#include "../rt.hpp"
#include "dates.hpp"

using namespace e::rt;
namespace {
QDateTime clamp(QDateTime t,int sign) {
    if(!t.isValid() || t.date().year()<100 || t.date().year()>9999)
        return sign<0?civil(QDate(100,1,1)):civil(QDate(9999,12,31),QTime(23,59,59));
    return t;
}
int sunday(QDate d) {return d.dayOfWeek()%7+1;}
QString chineseNumber(double value,bool simple) {
    if(!std::isfinite(value) || std::abs(value)>=1.e16) return {};
    auto digits=QString(simple?"零一二三四五六七八九":"零壹贰叁肆伍陆柒捌玖");
    auto units=QString(simple?" 十百千":" 拾佰仟");
    auto groups=QString(" 万亿兆");
    auto parts=QString::number(std::round(std::abs(value)*100.)/100.,'f',2).split('.');
    auto input=parts.first();
    QString result;
    bool needZero=false,nonzero=false;
    for(int i=0;i<input.size();++i) {
        int pos=input.size()-1-i;
        int n=input.at(i).digitValue();
        if(n) {
            if(needZero) result+=digits[0];
            result+=digits[n];
            if(pos%4) result+=units[pos%4];
            needZero=false;
            nonzero=true;
        } else needZero=!result.isEmpty();
        if(pos%4==0 && pos>0) {
            if(nonzero) result+=groups[pos/4];
            nonzero=false;
        }
    }
    if(result.isEmpty()) result+=digits[0];
    auto decimals=parts.last();
    while(decimals.endsWith('0')) decimals.chop(1);
    if(!decimals.isEmpty()) result+="点";
    for(auto ch:decimals) result+=digits[ch.digitValue()];
    return value<0?"负"+result:result;
}
}
extern "C" {
Object *e_upper_number(double value,i32 simple) {return text(chineseNumber(value,simple));}
Object *e_date_text(double d) {return text(dateText(civil(d)));}
Object *e_date_part_text(double d,i32 part) {return text(dateText(civil(d),part));}
double e_date(Object *s) {
    auto d=parseDate(str(s));
    return d.isValid()?serial(d.date(),d.time()):0.;
}
double e_now() {
    auto t=QDateTime::currentDateTime();
    return serial(t.date(),QTime(t.time().hour(),t.time().minute(),t.time().second()));
}
double e_date_make(i32 year,i32 month,i32 day,i32 hour,i32 minute,i32 second) {
    QDate first(qBound(100,year,9999),qBound(1,month,12),1);
    return serial(first.addDays(qBound(1,day,first.daysInMonth())-1),
                  QTime(qBound(0,hour,23),qBound(0,minute,59),qBound(0,second,59)));
}
i32 e_month_days(i32 y,i32 m) {return QDate(y,m,1).daysInMonth();}
i32 e_date_part(double serialValue,i32 index) {
    auto t=civil(serialValue);
    auto d=t.date();
    if(!d.isValid()) return 0;
    switch(index) {
    case 1:return d.year();
    case 2:return (d.month()-1)/3+1;
    case 3:return d.month();
    case 4:return (d.dayOfYear()-1)/7+1;
    case 5:return d.day();
    case 6:return t.time().hour();
    case 7:return t.time().minute();
    case 8:return t.time().second();
    case 9:return sunday(d);
    case 10:return d.dayOfYear();
    default:return 0;
    }
}
double e_date_only(double value,i32 time) {
    auto d=civil(value);
    return time?serial(QDate(2000,1,1),d.time()):serial(d.date());
}
double e_date_add(double value,i32 part,i32 count) {
    auto d=civil(value);
    switch(part) {
    case 1:d=d.addYears(qBound(-10000,count,10000));break;
    case 2:d=d.addMonths(qBound(-40000,count,40000)*3);break;
    case 3:d=d.addMonths(qBound(-120000,count,120000));break;
    case 4:d=d.addDays(count*7LL);break;
    case 5:d=d.addDays(count);break;
    case 6:d=d.addSecs(count*3600LL);break;
    case 7:d=d.addSecs(count*60LL);break;
    case 8:d=d.addSecs(count);break;
    default:return value;
    }
    d=clamp(d,count);
    return serial(d.date(),d.time());
}
double e_date_diff(double x,double y,i32 part) {
    auto a=civil(x),b=civil(y);
    auto first=a.date(),second=b.date();
    int years=first.year()-second.year();
    auto seconds=b.secsTo(a);
    switch(part) {
    case 1:return years;
    case 2:return years*4+(first.month()-1)/3-(second.month()-1)/3;
    case 3:return years*12+first.month()-second.month();
    case 4:return second.addDays(1-sunday(second)).daysTo(first.addDays(1-sunday(first)))/7;
    case 5:return x-y;
    case 6:return double(seconds/3600);
    case 7:return double(seconds/60);
    case 8:return double(seconds);
    default:return 0;
    }
}
} // extern "C"
