#include "local_origin.hpp"
#include "dependencies.hpp"

namespace e::test {
void requestTests() {
    LocalOrigin origin;
    auto p = Project::read("examples/HTTP/自检.eproj");
    auto target = MacroTarget::host();
    const auto module = qEnvironmentVariable("ECC_REQUEST_TEST_MODULE");
    if (!module.isEmpty()) {
        p.index.remove("模块");
        Dependencies::addModule(p, module, true);
        target = MacroTarget::parse(qEnvironmentVariable("ECC_REQUEST_TEST_TARGET"));
    }
    expectTarget(p, "HTTP 自检 39 失败 0\n", target, origin.address().toUtf8() + "\n");
    if (module.isEmpty())
        return;
    auto files = Project::create("网络文件", false);
    files.files[files.paths("源码").first()] = R"ecc(.版本 2
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 本地, 文本型
本地 ＝ 标准输入 (假)
调试输出 (网页_网络文件是否存在 (本地 ＋ “/bytes”), 网页_网络文件是否存在 (本地 ＋ “/fail”))
调试输出 (网络_取网络文件大小_对象版 (本地 ＋ “/bytes”), 网络_取网络文件大小_对象版 (本地 ＋ “/zero”), 网络_取网络文件大小_对象版 (本地 ＋ “/large”))
调试输出 (网络_取网络文件大小_对象版 (本地 ＋ “/fail”), 网络_取网络文件大小_对象版 (本地 ＋ “/unknown-length”))
调试输出 (网络_取网络文件大小_对象版 (“”), 网络_取网络文件大小_对象版 (本地 ＋ “/bytes”, “invalid”))
返回 (0)
)ecc";
    Dependencies::addModule(files, module, true);
    expectTarget(files, "真 假\n4 0 4294967297\n-1 -1\n-2 -2\n", target, origin.address().toUtf8() + "\n");
}
} // namespace e::test
