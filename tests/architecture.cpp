#include "bytecode.hpp"
#include "dependencies.hpp"
#include "preprocessor.hpp"
#include <cstdio>

using namespace e;

namespace {
Str bodyRows(const Str &text) {
    QStringList rows;
    for (auto line : text.split('\n')) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(".版本 ") || line.startsWith(".程序集 ") ||
            line.startsWith(".子程序 ") || line.startsWith(".局部变量 "))
            continue;
        rows << line;
    }
    return rows.join('\n');
}
// Exercise the file format only. All data is empty, none of the source is
// compiled or run, and the project and SDK declarations stay in memory.
void verifyRange(const Str &before, const Str &guarded, const Str &after, int hits = 1) {
    auto p = Project::create("架构检查", false);
    Dependencies::addNativeLibrary(p, "spec");
    auto source = p.paths("源码").first();
    auto body = bodyRows(before + "\n" + guarded + "\n" + after);
    p.files[source] = (".版本 2\n.程序集 检查\n.子程序 检查范围\n.局部变量 空数据, 字节集\n" + body +
                       "\n.子程序 甲\n.子程序 乙\n.子程序 丙\n.子程序 条件, 逻辑型\n")
                          .toUtf8();
    auto binary = encodeLegacy(p, {});
    Stats stats;
    auto imported = decodeLegacy(binary, {}, &stats);
    require(!stats.undecoded && stats.x86Statements == hits, "架构命中计数错误\n" + body);
    require(legacyX86Blocks(imported) == int(!guarded.isEmpty()), "条件块数量错误\n" + body);
    require(encodeLegacy(imported, {}) == binary, "原始字节发生变化\n" + body);
    auto file = imported.editableSources().first();
    for (auto target : QStringList{"win32", "win64", "windows-arm64", "linux-x86", "macos-arm64"}) {
        auto active = preprocess(imported, MacroTarget::parse(target), true);
        auto expected = target == "win32" ? body : bodyRows(before + "\n" + after);
        auto actual = bodyRows(utf8(active.files[file]));
        require(actual == expected, target + " 保护范围错误\n预期\n" + expected + "\n实际\n" + actual);
    }
}
void verifyControlFlow() {
    verifyRange(R"ecc(.禁用 .如果 (取变量地址 (空数据))
甲 ()
.否则
乙 ()
.如果结束
.禁用 .判断开始 (取变量地址 (空数据))
甲 ()
.判断 (取变量地址 (空数据))
乙 ()
.默认
丙 ()
.判断结束
.禁用 .循环判断首 ()
甲 ()
.循环判断尾 (取变量地址 (空数据))
.禁用 置入代码 (空数据))ecc",
                {}, {}, 0);
    verifyRange(".禁用 .如果真 (取变量地址 (空数据))\n甲 ()", "置入代码 (空数据)", "乙 ()\n.如果真结束");
    verifyRange(
        ".判断开始 (条件 ())\n甲 ()\n.禁用 .判断 (取变量地址 (空数据))\n乙 ()\n.默认\n丙 ()\n.判断结束", {},
        {}, 0);
    verifyRange("甲 ()", R"ecc(.判断开始 (条件 ())
甲 ()
.判断 (取变量地址 (空数据))
乙 ()
.默认
丙 ()
.判断结束)ecc",
                "乙 ()");
    verifyRange("甲 ()", ".循环判断首 ()\n乙 ()\n.循环判断尾 (取变量地址 (空数据))", "丙 ()");
    verifyRange("甲 ()", R"ecc(.如果真 (取变量地址 (空数据))
.草稿 如果真, “待补”
乙 ()
.如果真结束
甲 ()
.如果真结束)ecc",
                "丙 ()");
    verifyRange("甲 ()", R"ecc(.如果 (取变量地址 (空数据))
.草稿 如果, “待补”
乙 ()
.否则
丙 ()
.如果结束
.否则
置入代码 (空数据)
.如果结束)ecc",
                "乙 ()", 2);
}
} // namespace

int main() {
    // Only library identities and SDK ordinals are needed for this check.
    struct Case {
        Str name, guid;
        QSet<Id> protectedIds;
    };
    const Case cases[]{
        {"KrnLn", "{D09F2340-8185-11D3-96F6-AAF844C7E325}", {207, 579, 580, 581, 625, 656, 663, 664, 665}},
        {"SPEC", "A512548E76954B6E92C21055517615B0", {0, 1, 2, 3, 6, 8, 9, 10, 11, 15}},
        {"bmpoperate", "42305932-06E6-47A5-AC79-8BDCDC58DF61", {23}},
        // The native code editor exchanges opaque document IDs between views.
        {"codestyleedit", "{E5E6A8E356A843BD94609DDD678BD6D8}", {}},
        {"CommObj", "{A068799B-7551-46B9-8CA8-EEF8357AFEA4}", {70, 71, 130, 131}},
        {"SHELLEX", "DA19AC3ADD2F4121AAD84AC5FBCAFC71", {12}}};
    try {
        Symbols symbols;
        symbols.libs.resize(4);
        for (const auto &item : cases) {
            symbols.libs[0].name = "已改名";
            symbols.libs[0].guid = item.guid;
            symbols.libs[1].name = item.name;
            symbols.libs[2].name = item.name;
            symbols.libs[2].guid = "{00000000-0000-0000-0000-000000000001}";
            symbols.libs[3].name = "自定义库";
            for (Id ordinal = 0; ordinal < 688; ++ordinal) {
                bool expected = item.protectedIds.contains(ordinal);
                Str label = item.name + " " + Str::number(ordinal);
                require(symbols.legacyX86Command(0, ordinal) == expected, "未按原始 GUID 判断 " + label);
                require(symbols.legacyX86Command(1, ordinal) == expected,
                        "缺少 GUID 时库名回退有误 " + label);
                require(!symbols.legacyX86Command(2, ordinal), "误标同名但标识不同的库 " + label);
                require(!symbols.legacyX86Command(3, ordinal), "误标自定义库 " + label);
            }
        }
        for (int lib : {-3, -2, -1, 4})
            require(!symbols.legacyX86Command(lib, 656), "误标 DLL、用户方法或无效库号");
        verifyControlFlow();
        std::puts("架构标记、GUID 匹配、禁用与嵌套流程保护、原版字节往返通过");
    } catch (const Error &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
