#include <cstdint>
#include <cstring>

namespace {
struct Point {std::int16_t x,y;};
struct Entry {
    std::uint8_t id;
    double weight;
    Point points[2];
    std::int32_t flag;
    std::uint8_t name[5];
    char *label;
    char *messages[2];
    std::uint8_t *data;
};
}
#ifdef _WIN32
#define EXPORTED __declspec(dllexport)
#else
#define EXPORTED __attribute__((visibility("default")))
#endif
extern "C" EXPORTED int update_entry(Entry *first,Entry *second,Point *offsets,
                                     std::int32_t *flag,std::int32_t *optional,
                                     char *text,char *alias,std::uint8_t *data) {
    if(!first || first!=second || !offsets || !flag || optional) return -1;
    if(first->id!=7 || first->weight!=1.25 || first->points[1].x!=-6 || first->flag!=1) return -2;
    if(first->name[0]!='A' || offsets[0].y!=17 || *flag!=0) return -3;
    if(!first->label || std::strcmp(first->label,u8"中文") || !first->messages[0] ||
       std::strcmp(first->messages[0],"abc") || !first->data || first->data[2]!=255) return -4;
    if(!text || text!=alias || !data || data[1]!=0 || data[2]!=1) return -5;
    std::memcpy(first->label,"new",4);
    first->messages[0][2]='!';
    first->messages[1]=nullptr;
    first->data[2]=7;
    std::memcpy(text,u8"测试",7);
    data[2]=2;
    first->weight=2.5;
    first->points[0].y=47;
    first->flag=0;
    first->name[1]='B';
    offsets[1].x=-13;
    *flag=256;
    return 42;
}
