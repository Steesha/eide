#include "../libs/catalog.hpp"

namespace e::catalog {
void addProcessorPlatform(Catalog &c) {
    c.command(2804, "系统取处理器资料", "e_cpu_info", boolean,
              {{"序号", integer}, {"名称", string, ref}, {"描述", string, ref}, {"厂商", string, ref}},
              "本机物理处理器从 1 开始编号。不存在时清空各项并返回假。");
    c.command(2805, "系统取处理器布局", "e_cpu_layout", boolean,
              {{"序号", integer},
               {"架构", integer, ref},
               {"位数", integer, ref},
               {"核心数", integer, ref},
               {"线程数", integer, ref},
               {"一级缓存", integer, ref},
               {"二级缓存", integer, ref},
               {"三级缓存", integer, ref}},
              "缓存按每级最大的数据或统一缓存计算，单位为 KB。未知项返回 -1。");
    c.command(2806, "系统取处理器频率", "e_cpu_mhz", integer, {{"序号", integer}, {"最大", boolean}},
              "返回指定处理器首个逻辑核心的当前或最大频率，单位为 MHz。系统没有提供时返回 -1。");
    c.command(2807, "系统取界面语言", "e_ui_languages", string, {},
              "返回本机界面语言标记，使用换行符分隔。Windows 返回安装的语言包。");
    c.command(2816, "系统取处理器签名", "e_cpu_signature", boolean,
              {{"版本", integer, ref}, {"特性", integer, ref}},
              "返回当前 x86 或 x64 处理器的版本和特性位。它们并非唯一序列号。其他架构返回假并清零两项。");
}
} // namespace e::catalog
