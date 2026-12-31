#include "local_origin.hpp"
#include "dependencies.hpp"

namespace e::test {
void requestTests() {
    LocalOrigin origin;
    auto p=Project::read("examples/HTTP/自检.eproj");
    auto target=MacroTarget::host();
    const auto module=qEnvironmentVariable("ECC_REQUEST_TEST_MODULE");
    if(!module.isEmpty()) {
        p.index.remove("模块");
        Dependencies::addModule(p,module,true);
        target=MacroTarget::parse(qEnvironmentVariable("ECC_REQUEST_TEST_TARGET"));
    }
    expectTarget(p,"HTTP 自检 30 失败 0\n",target,origin.address().toUtf8()+"\n");
}
} // namespace e::test
