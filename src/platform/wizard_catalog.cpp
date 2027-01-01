#include "../libs/catalog.hpp"

namespace e::catalog {
void addWizardPlatform(Catalog &c) {
    c.command(780, "平台向导记录", "e_os_wizard_record", 0,
              {{"操作", integer},
               {"项目类型", integer},
               {"项目名称", string},
               {"属性", integer},
               {"值", 0x80000000, tagged}});
    c.command(781, "平台向导语句", "e_os_wizard_code", 0,
              {{"操作", integer}, {"子程序", string}, {"标记", string}, {"文本", string}});
    c.command(782, "平台向导清除", "e_os_wizard_clear", 0);
    c.command(783, "平台向导路径", "e_os_wizard_path", 0, {{"输出文件", string}});
    c.command(784, "平台向导生成", "e_os_wizard_generate", string,
              {{"模板程序", binary}, {"独立输出", boolean}});
    c.command(785, "平台向导工程", "e_os_wizard_project", string, {{"模板工程", string}});
}
} // namespace e::catalog
