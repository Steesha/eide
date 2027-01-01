#include "../libs/catalog.hpp"

namespace e::catalog {
void addEnvironmentPlatform(Catalog &c) {
    c.command(2811, "系统取程序文件路径", "e_program_path", string, {},
              "返回当前可执行文件的绝对路径，包含文件名。");
    c.command(2812, "系统读环境项", "e_setting_env_read", string, {{"当前用户", boolean}, {"名称", string}},
              "读取 Windows 用户或系统环境项的原文，保留 %变量% 引用。");
    c.command(2813, "系统写环境项", "e_setting_env_write", boolean,
              {{"当前用户", boolean}, {"名称", string}, {"值", string}},
              "保存 Windows 环境项。权限不足或平台不支持时返回假，当前进程的环境保持不变。");
    c.command(2814, "系统删除环境项", "e_setting_env_remove", boolean,
              {{"当前用户", boolean}, {"名称", string}},
              "删除指定的 Windows 环境项。权限不足或平台不支持时返回假。");
    c.command(2815, "系统取环境项列表", "e_setting_env_list", string,
              {{"当前用户", boolean}, {"成功", boolean, ref}},
              "以名称=值的形式返回 Windows 环境项数组。平台不支持时成功参数为假。");
    c.signatures[2815].result += "[]";
    c.signatures[2815].abi->flags |= 64;
}
} // namespace e::catalog
