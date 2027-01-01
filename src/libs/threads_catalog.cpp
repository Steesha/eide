#include "catalog.hpp"

namespace e::catalog {
void addThreadsPlatform(Catalog &c) {
    Parameter permit{"进入许可证", integer}, thread{"线程句柄", integer};
    c.command(2070, "平台启动线程", "e_thread_start", boolean,
              {{"线程入口", 0x80000006, integerCallback},
               {"参数数据", integer},
               {"线程句柄", integer, optional | ref}});
    c.command(2071, "平台创建进入许可证", "e_thread_permit_new", integer);
    c.command(2072, "平台删除进入许可证", "e_thread_permit_delete", boolean, {permit});
    c.command(2073, "平台进入许可区", "e_thread_enter", 0, {permit});
    c.command(2074, "平台退出许可区", "e_thread_leave", 0, {permit});
    c.command(2075, "平台等待线程", "e_thread_wait", boolean, {thread, {"等待时间", integer}});
    c.command(2076, "平台请求线程退出", "e_thread_stop", boolean, {thread});
    c.command(2077, "平台关闭线程句柄", "e_thread_close", boolean, {thread});
    c.command(
        2855, "系统启动参数线程", "e_thread_start_values", integer,
        {{"入口", 0x80000006, workerEntry},
         {"参数表", 0x80000000, 32},
         {"每项字节数", integer},
         {"初始挂起", boolean},
         {"线程编号", integer, ref}},
        "只允许本程序已引用的普通子程序。参数逐项按值复制，0 表示文本或字节集，4 和 8 表示数值位宽组。成功返回 Windows 线程句柄。");
    c.commandPlatforms[2855] = QStringList{"Windows"};
}
} // namespace e::catalog
