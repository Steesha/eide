#include "catalog.hpp"

namespace e::catalog {
Library threadsLibrary() {
    Catalog c("EThread","5F99C1642A2F4e03850721B4F5D7C3F8","多线程支持库",2,0,8);
    Parameter permit{"进入许可证",integer},thread{"线程句柄",integer};
    c.command(0,"启动线程","e_thread_start",boolean,
              {{"欲执行的子程序",0x80000006},{"参数数据",integer,optional},{"线程句柄",integer,optional|ref}},
              "执行本工程的普通子程序，入口可无参数或接收一个整数。省略句柄时在线程退出后自动回收。");
    c.command(1,"创建进入许可证","e_thread_permit_new",integer,{},"创建可重复进入的互斥许可证，失败时返回 0。");
    c.command(2,"删除进入许可证","e_thread_permit_delete",boolean,{permit},"许可证仍被占用或有线程等待时返回假。");
    c.command(3,"进入许可区","e_thread_enter",0,{permit},"等待取得许可。同一线程可以嵌套进入，每次进入都应配对退出。");
    c.command(4,"退出许可区","e_thread_leave",0,{permit});
    c.command(5,"等待线程","e_thread_wait",boolean,{thread,{"等待时间",integer,optional}},
              "按毫秒等待，省略、0 或负数表示无限等待。超时、句柄无效或等待自身时返回假。");
    c.command(6,"强制结束线程","e_thread_stop",boolean,{thread},
              "请求本程序的线程协作退出。成功表示请求已发出，使用等待线程确认执行结束。");
    c.command(7,"关闭线程句柄","e_thread_close",boolean,{thread},"释放句柄，正在执行的线程仍会继续运行。");
    const auto aliases=Str("CreateThread CreateCriticalSection DeleteCriticalSection EnterCriticalSection "
                           "LeaveCriticalSection WaitThread TerminateThread CloseThreadHandle").split(' ');
    for(int i=0;i<aliases.size();++i) c.signatures[i].english=aliases[i];
    return c;
}
} // namespace e::catalog
