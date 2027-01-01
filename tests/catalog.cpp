#include "core/commands.hpp"
#include <cstdio>

using namespace e;

namespace {
void builtins() {
    Library lib;
    coreSymbols(lib);
    require(lib.commands.size() == 688 && lib.commands == core::commandNames() &&
                lib.group.size() == lib.commands.size() && lib.signatures.size() == lib.commands.size(),
            "核心库命令编号与名称、分组、签名一一对应");
    for (int i = 0; i < lib.commands.size(); ++i) {
        require(!lib.commands.at(i).isEmpty() && lib.signatures.contains(i),
                "缺少命令或签名 " + Str::number(i));
        const auto &signature = lib.signatures.constFind(i).value();
        for (auto it = signature.defaults.cbegin(); it != signature.defaults.cend(); ++it)
            require(it.key() >= 0 && it.key() < signature.args.size(),
                    "默认参数越界 " + lib.commands.at(i));
    }
    const auto loop = lib.signatures.value(9);
    require(lib.commands.at(9) == "变量循环首" && loop.english == "for" && loop.args.size() == 4 &&
                loop.defaults.value(0) == 1 && loop.defaults.value(2) == 1,
            "循环补全使用同一条命令的别名和初值");
    require(lib.commands.at(76) == "取文本长度" && lib.signatures.value(76).result == "整数型" &&
                lib.signatures.value(76).english == "len" && lib.group.at(76) == 9,
            "文本命令保留名称、分组和返回值");
    require(lib.group.at(586) < 0 && lib.signatures.value(586).english == "IsEmpty" &&
                lib.commands.at(687) == "UTF16到文本",
            "成员与末尾命令保持原编号");
}

void overlay() {
    Library loaded;
    coreSymbols(loaded);
    auto &value = loaded.signatures[76];
    value.english = "Example";
    value.notes = QStringList{"注解"};
    value.abi = Library::Signature::Abi{};
    value.result.clear();
    value.args.clear();
    coreSymbols(loaded);
    const auto merged = loaded.signatures.value(76);
    require(merged.english == "Example" && merged.notes.value(0) == "注解" && merged.abi.has_value() &&
                merged.result == "整数型" && merged.args.size() == 1,
            "补全缺少的声明时保留外部接口的别名、说明和 ABI");
    Library fresh;
    coreSymbols(fresh);
    require(fresh.signatures.value(76).english == "len" && fresh.signatures.value(76).notes.isEmpty(),
            "更改一个工程不会污染共享的核心库声明");
}
} // namespace

int main() {
    try {
        builtins();
        overlay();
    } catch (const Error &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
