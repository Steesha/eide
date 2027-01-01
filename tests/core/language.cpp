#include "fixtures.hpp"
#include "suite.hpp"
#include "syntax.hpp"
#include <QFile>

namespace e::tests {
namespace {
void testEnglishNames() {
    const auto native = Library::load({}, "krnln");
    auto check = [](const Library &lib) {
        test(lib.commands.size() == 688 && lib.signatures.value(9).english == "for" &&
                 lib.signatures.value(7).english == "counter" && lib.signatures.value(3).english == "while",
             "核心库英文循环名");
        int count = 0;
        for (auto &sig : lib.signatures)
            if (!sig.english.isEmpty())
                ++count;
        test(count == 681 && lib.typeEnglish.value(10) == "Button" &&
                 lib.constantEnglish.value(6) == "black" &&
                 lib.memberEnglish.value(10).value("标题") == "caption",
             "系统核心库英文接口");
    };
    check(native);
    Library saved;
    QSet<Str> used;
    for (auto &s : native.commands)
        used.insert(s);
    used << "按钮" << "标签" << "标题" << "黑色";
    saved.applyReferences(native.references(used));
    check(saved);
    auto path = Str("installed/e/lib/krnln.fne");
    if (!QFileInfo::exists(path))
        return;
    const auto sdk = Library::fromFile(path);
    check(sdk);
    for (int i = 0; i < sdk.commands.size(); ++i)
        test(native.signatures.value(i).english == sdk.signatures.value(i).english,
             Str("系统核心库英文命令 %1").arg(i));
    test(sdk.constantEnglish == native.constantEnglish && sdk.typeEnglish == native.typeEnglish &&
             native.memberEnglish == sdk.memberEnglish,
         "无 FNE 时保持属性、类型和常量英文名");
}

void testWizardSdk() {
    const Str file = "installed/e/lib/ewizard.fne";
    if (!QFileInfo::exists(file))
        return;
    const auto sdk = Library::fromFile(file);
    test(sdk.commands.size() == 16 &&
             sdk.signatures.value(1).args ==
                 QStringList{"子程序名称 文本型", "标记名 文本型", "复制到标记名 文本型"} &&
             sdk.signatures.value(5).args.value(3) == "修改值 通用型" &&
             sdk.signatures.value(13).args ==
                 QStringList{"模板程序数据 字节集", "[是否关闭源程序 逻辑型]"} &&
             sdk.signatures.value(15).args == QStringList{"模块文件名 文本型"},
         "参数表部分初始化的易向导保留全部参数");
}

void testCalcSdk() {
    auto port = nativeLibrary("eCalc");
    test(!port.sourceProject.isEmpty() && port.nativeTypes.size() == 11 &&
             port.nativeSymbols.size() == 103 && port.group.count(-1) == 97 && port.group.count(0) == 15 &&
             port.unavailableCommands.size() == 9,
         "数值计算源码库的公开方法、构造析构与隐藏保留项");
    auto path = Str("installed/e/lib/eCalc.fne");
    if (!QFileInfo::exists(path))
        return;
    auto lib = Library::fromFile(path);
    test(port.types == lib.types && port.typeEnglish == lib.typeEnglish && port.commands == lib.commands &&
             port.group == lib.group && port.members == lib.members && port.guid == lib.guid &&
             port.major == lib.major && port.minor == lib.minor,
         "原版数值计算支持库的类型、命令编号和可见性");
    for (int i = 0; i < lib.commands.size(); ++i) {
        auto sdk = lib.signatures.value(i);
        auto method = port.signatures.value(i);
        auto msg = Str("原版方法签名 %1 %2").arg(i).arg(lib.commands[i]);
        if (port.unavailableCommands.contains(i)) {
            test(!lib.group[i] && !port.nativeSymbols.contains(i) && !port.implementations.contains(i),
                 msg + " 仅保留原型");
        } else {
            test(port.nativeSymbols.contains(i) && port.implementations.value(i).line > 0 && method.abi &&
                     sdk.abi && method.abi->result == sdk.abi->result &&
                     !((method.abi->flags ^ sdk.abi->flags) & 68),
                 msg + " 源码实现");
        }
        test(method.english == sdk.english && method.result == sdk.result && method.args == sdk.args &&
                 method.defaults == sdk.defaults,
             msg + "  " + method.args.join(", ") + " / " + sdk.args.join(", "));
        for (auto owner = lib.members.cbegin(); owner != lib.members.cend(); ++owner)
            if (owner.value().contains(i))
                test(port.members.value(owner.key()).contains(i), msg + " 所属类型");
    }
}

void testLexer() {
    using K = TokenKind;
    Str text = "．子程序 例子，整数型\r\n  宽度＝１２．５＊(3＋4) ＇ 全角\n"
               "标签.标题 ＝ “引号内的'符号，换行😀” ' 备注\r"
               "命令 (数组[1][下标],, [2020年2月3日], &例子, #常量, 真, 0.85e-2)\n";
    auto tokens = Lexer(text).all();
    int off = 0, byte = 0;
    auto bytes = text.toUtf8();
    QMap<K, int> counts;
    for (auto &t : tokens) {
        test(t.offset == off && t.byteOffset == byte, "token 偏移连续");
        test(text.mid(off, t.length) == t.raw && bytes.mid(byte, t.byteLength) == t.raw.toUtf8(),
             "token 原文");
        off += t.length;
        byte += t.byteLength;
        counts[t.kind]++;
        if (t.raw == "宽度")
            test(t.line == 2 && t.column == 3, "行列坐标");
        if (t.raw == "１２．５")
            test(t.spelling == "12.5", "全角数值");
    }
    test(tokens.first().kind == K::Directive && tokens.first().spelling == ".子程序" &&
             tokens.last().kind == K::End && tokens.last().line == 5,
         "指令和 EOF");
    test(off == text.size() && byte == bytes.size(), "token 无损重建输入");
    test(counts[K::Comment] == 2 && counts[K::Newline] == 4 && counts[K::Date] == 1 &&
             counts[K::LeftBracket] == 2 && counts[K::Hash] == 1 && counts[K::Text] == 1 &&
             !counts[K::Invalid],
         "词类");
    auto lines = sourceLines(text, "例.ecc");
    test(lines.size() == 4 && lines[0].fields == QStringList{"例子", "整数型"}, "全角声明与换行");
    test(lines[1].parse().format() == "宽度 ＝ 12.5 × (3 ＋ 4)", "表达式优先级");
    test(lines[2].comment == "备注" && lines[2].parse().args.last().text.endsWith("😀"), "引号和注释");
    for (const auto &head :
         {Str(".子程序 获取, 文本型, 公开, "), Str(".参数 参数名, 整数型, 参考, "),
          Str(".程序集 窗口程序集1, , , "), Str(".类 计数, 基类, 终结, "), Str(".数据类型 数据, 公开, "),
          Str(".成员 项目, 整数型, , \"2,3\", "), Str(".DLL命令 名称, , \"lib\", \"entry\", , "),
          Str(".外部命令 名称, , \"lib\", \"entry\", linux, , "), Str(".常量 数值, 1, 公开, ")}) {
        const Str note = "首段，第二段,  第三段，";
        const auto line = splitLine(head + note + "  ' 行注释", 1, {});
        test(line.fields.last() == note && line.comment == "行注释" &&
                 declaration(line.directive, line.fields) == head + note,
             "备注中的逗号不产生新字段 " + head);
    }
    auto args = lines[3].parse().args;
    test(args.size() == 8 && args[2].empty() && args[4].kind == Expr::Pointer, "省略参数与子程序指针");
    test(expression("“字” ＋ \"a\\\"b\"").args.last().text == "a\"b", "双引号转义");
    reject([] { splitLine("  调用(“未闭合)", 8, "语法.ecc"); }, "语法.ecc:8  第 6 列");
    auto condition = statement("选中[1] = 数量 >= 2 且 计数 = 4");
    test(condition.text == "＝" && condition.args[1].text == "且" &&
             condition.args[1].args[0].text == "≥" && expression("a = b 且 c = d").text == "且",
         "赋值应保留整个逻辑表达式，条件中的等号仍是比较");
    auto compare = console(
        ".局部变量 通过, 逻辑型, , , 兼容，保留, 全文\n通过 = 1 < 2 且 4 = 2 + 2\n调试输出 (通过)\n返回 (0)");
    auto original = encodeLegacy(compare, {});
    auto decoded = decodeLegacy(original, {});
    test(decoded.files.value(decoded.paths("源码").first()).contains("兼容，保留, 全文"),
         "声明备注无损写入原版格式");
    test(run(compare) == "真\n" && run(decoded) == "真\n" && encodeLegacy(decoded, {}) == original,
         "赋值右侧的比较和逻辑表达式运行及原格式往返");
    reject([] { expression("1 + )"); }, "第 5 列");
    reject([] { expression(Str(2000, '(') + "1"); }, "嵌套过深");
    auto partial = Lexer("“漏引号\n.子程序 后续").all();
    test(partial[0].kind == K::Invalid && partial[2].kind == K::Directive, "词法错误可恢复");
}
} // namespace

void languageTests() {
    testEnglishNames();
    testWizardSdk();
    testCalcSdk();
    testLexer();
}
} // namespace e::tests
