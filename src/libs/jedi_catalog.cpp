#include "catalog.hpp"
#include "jedi.hpp"

namespace e::catalog {
Library jediLibrary() {
    Catalog c("jedi", "{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}", "jedi", 1, 0, 9);
    vcl::addWidgets(c, vcl::jediDefinitions());
    c.eventSignatures[1].insert("组合手势", {"", {"手势文本, 文本型"}});
    Parameter x{"鼠标横向位置", integer}, y{"鼠标纵向位置", integer}, file{"文件名", string};
    c.method(1, 0, "开始", nullptr, 0, {x, y});
    c.method(1, 1, "结束", nullptr, 0);
    c.method(1, 2, "跟踪", nullptr, 0, {x, y});
    c.method(2, 3, "按下", nullptr, 0);
    c.method(3, 4, "按下", nullptr, 0);
    c.method(4, 5, "载入文件", nullptr, boolean, {file});
    c.method(4, 6, "存入文件", nullptr, boolean, {file});
    c.method(4, 7, "打开", nullptr, boolean);
    c.method(6, 8, "按下", nullptr, 0);
    return c;
}
} // namespace e::catalog
