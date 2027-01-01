#include "preprocessor.hpp"
#include <QCoreApplication>
#include <QTextStream>

using namespace e;
namespace {
const Str file = "宏测试.ecc";

Str expanded(const Str &text, const Str &target = "win32") {
    auto platform = MacroTarget::parse(target);
    auto strict = expandSource(text, file, {}, platform, true);
    auto preview = expandSource(text, file, {}, platform, true, true);
    require(strict.text == preview.text && strict.inactive == preview.inactive, "编辑预览与构建结果不同");
    return strict.text;
}
void reject(const Str &text, const Str &expected) {
    try {
        expandSource(text, file, {}, MacroTarget::legacy());
    } catch (const Error &error) {
        require(error.message.contains(file + ":") && error.message.contains(expected),
                "宏错误定位不正确 " + error.message);
        return;
    }
    fail("应报告宏错误 " + expected);
}

void constants() {
    auto source = R"ecc(#define 区 8
#define 色 11
#define 隐藏 #区.色
#define 读(x) #区.x + #x.色 + x
调试输出 (#区.色, ＃区．色, # 区 . 色, # 色, 隐藏, 读(色), 色)
调试输出 (“#区.色”, "色") ' 色)ecc";
    require(expanded(source) ==
                "调试输出 (#区.色, ＃区．色, # 区 . 色, # 色, #区.色, #区.x + #x.色 + 11, 11)\n"
                "调试输出 (“#区.色”, \"色\") ' 色",
            "常量的库名和成员名应保持原样");
    require(expanded("#define F(x) x\n调试输出 (#区.F (1), F(2))") == "调试输出 (#区.F (1), 2)",
            "常量名与函数宏重名");
    require(expanded("#define x10 3\n#define b11 2\n#if 0x10 == 16 && 0b11 == 3\nx10 + b11\n#endif") ==
                "3 + 2",
            "进制字面量不能被同名宏替换");
}

void aliases() {
    auto source = R"ecc(#define 平台(x) ((x)==32)
#define 选择 平台
#define 转发 选择
#define 间接(f) f
#如果 转发(PTR_BITS)
#define 计算(x, y) x + y
#否则
#define 计算(x, y) x - y
#如果结束
#define 入口 计算
间接(入口) （调用 (1, 2)， ｛3，4｝）)ecc";
    require(expanded(source) == "调用 (1, 2) + ｛3，4｝" &&
                expanded(source, "windows-arm64") == "调用 (1, 2) - ｛3，4｝",
            "函数宏别名应在条件和源码中展开");
    require(expanded("#define A(x) ((x)+1)\n#define B A\nB(B(1)), B, B(2)") == "((((1)+1))+1), A, ((2)+1)",
            "别名多次调用、嵌套与不带参数时的处理");
    reject("#define A B\n#define B(x) A(x)\nA(1)", "递归宏");
    reject("#define F(a,b) a\n#define G F\nG(1)", "需要 2 个参数");
    reject("#define F(a) a\n#define G F\nG({1,2])", "宏参数括号不匹配");
}
void boundaries() {
    const Str macros = "#define 取(x) x\n#define 间接 取\n#define 空()\n";
    require(expanded(macros + ".如果真 (取(真)且 间接(假)或 取(甲)且 真)") ==
                ".如果真 (真 且 假 或 甲 且 真)",
            "相邻中文操作数和运算符在宏展开后保持分词");
    require(expanded(macros + "取(𠀀)𠀁，取(１)２，取(1).2，取(1)e2，1空()2，取(<)=") ==
                "𠀀 𠀁，１ ２，1 .2，1 e2，1 2，< =",
            "宏边界保护扩展汉字、数字、空替换与运算符");
    require(expanded(macros + "#define 参数(x) 7x\n参数(3)") == "7 3", "替换形参时也保护词法边界");
    const Str original = "  对象.成员 (#库.常量, 0x10, 12.3e+4)  ' 取(真)且 假";
    require(expanded(macros + original) == original, "未替换的空白、标点、数字和注释保持原文");
    require(expanded(macros + "取(对象).成员 (取(#库.常量),取(0x10),取(1)+2,取(甲)  且 假)") ==
                "对象.成员 (#库.常量,0x10,1+2,甲  且 假)",
            "替换边界不多插空格或破坏成员访问");
}
void predicates() {
    auto source = R"ecc(#定义 旧版 已定义(WIN32) 且 是否定义 X86
#define 可用(x) (defined(x) && (x > 0))
#if 旧版 && 可用(_M_IX86)
旧
#elif 可用(_M_X64)
新
#else
其他
#endif
已定义 (普通变量))ecc";
    require(expanded(source) == "旧\n已定义 (普通变量)" &&
                expanded(source, "win64") == "新\n已定义 (普通变量)" &&
                expanded(source, "windows-arm64") == "其他\n已定义 (普通变量)",
            "架构别名在条件中查询宏名，在常规语句中保留同名命令");
    reject("#define 判断(x) 已定义(x)\n#if 判断(1)\n#endif", "defined 缺少宏名");
    reject("#define 旧 已定义(WIN32\n#if 旧\n#endif", "defined 缺少右括号");
    require(expanded("＃如果 （１ ＜＜ ２） ＝＝ ４ ＆＆ ！假 ｜｜ （１ ／ ０）\n通过\n＃如果结束") ==
                "通过",
            "全角组合运算符和或运算短路");
    require(
        expanded(
            "＃如果 ０ ＆＆ （１ ／ ０）\n错\n＃否则如果 （８ ＞＞ ２） ！＝ ３ ＆＆ （１ ｜ ２ ＆ ４） ＝ １\n通过\n＃如果结束") ==
            "通过",
        "全角 #elif、与运算短路和位运算优先级");
    require(expanded("#if 1 ＜= 1 && 3 >＝ 2 && (3 ＾ 1) == 2 && ～0 ＝ -1\n通过\n#endif") == "通过",
            "混合宽度条件比较、按位异或和取反");
    require(expanded("#if 1\n对象 ＝ １ ＜＜ ２ ＆＆ ！假\n#endif") == "对象 ＝ １ ＜＜ ２ ＆＆ ！假",
            "条件运算符扩展不改写普通语句");
    reject("#if 1 ＜ ＜ 2\n#endif", "需要整数或宏名");
}

void detection() {
    Str text = "　＃定义 数 7\r\n　＃如果定义 WIN32\r\n调试输出 (数)\r\n　＃否则\r\n跳过\r\n　＃如果结束";
    require(hasDirectives(text) && hasDirectives(QChar(0xfeff) + text),
            "全角缩进和 UTF-8 BOM 后的预处理指令");
    require(!hasDirectives("　＃换行符\n' #define 宏 1\n调试输出 (\"#ifdef\")"),
            "常量、注释和字符串不是指令");
    auto p = Project::create("预处理", false);
    auto path = p.editableSources().first();
    p.files[path] = ".局部变量 WIN32, 整数型\n调试输出 (PTR_BITS, WIN32)";
    require(!usesMacros(p) && preprocess(p, MacroTarget::legacy()).files == p.files,
            "保留旧工程中与内置宏同名的符号");
    p.files[path] = text.toUtf8();
    require(usesMacros(p) && preprocess(p, MacroTarget::legacy(), true).files[path] == "调试输出 (7)",
            "工程启用全角缩进的指令");
    auto preview = expandSource(text, file, {}, MacroTarget::legacy(), false, true);
    require(preview.inactive == QSet<int>{5} && preview.text.count('\n') == 5 &&
                preview.changes.size() == 1 && preview.changes.first().line == 1 &&
                preview.changes.first().name == "数" && preview.changes.first().replacement == "7",
            "保留编辑器行号、无效行和宏改动");
    auto draft = Str("#if 1\n#error 编辑中");
    require(expandSource(draft, file, {}, MacroTarget::legacy(), false, true).text == "\n",
            "编辑中的条件块可暂未闭合");
    auto partial = Str("#if 1\n#define\n#if (\n不应出现\n#else\n外部分支\n#endif\n#else\n不应出现\n#endif");
    auto incomplete = expandSource(partial, file, {}, MacroTarget::legacy(), false, true);
    require(incomplete.text.contains("外部分支") && !incomplete.text.contains("不应出现") &&
                incomplete.text.count('\n') == partial.count('\n'),
            "局部语法未完成时保留外部宏分支和行号");
    reject(partial, "缺少宏名");
    auto guarded = legacyX86Guard + "\n调试输出 (WIN32, X86, 工程值)\n#如果结束\n";
    auto original = expandSource(guarded, file, {{"工程值", 8}}, MacroTarget::legacy(), true);
    require(original.text == "调试输出 (WIN32, X86, 8)\n" && original.sourceLines.value(0) == 2,
            "保护标记不覆盖原有变量，显式宏仍可使用，紧凑输出仍保留原行号");
    reject(draft, "编辑中");
    reject("#if 1\n调试输出 (1)", "缺少 #endif");
}

void expansionLimits() {
    auto data = "{" + Str("0,").repeated(33000) + "1}";
    auto line = "调试输出 (" + data + ")";
    require(expanded("#if 1\n" + line + "\n#endif") == line, "原始长数组不应计入新增展开量");
    require(expanded("#define 原样(x) x\n原样(" + data + ")") == data, "长数组作为参数传递时不重复计数");
    auto p = Project::create("长数组", false);
    auto path = p.editableSources().first();
    auto header = Str(".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n.局部变量 数据, 字节集\n");
    p.files[path] = (header + "数据 ＝ " + data + "\n返回 (0)\n").toUtf8();
    auto raw = encodeLegacy(p, {});
    p.files[path] = (header + legacyX86Guard + "\n数据 ＝ " + data + "\n#如果结束\n返回 (0)\n").toUtf8();
    require(encodeLegacy(p, {}) == raw, "仅添加架构保护不应改变原格式中的长数组");
    auto text = quote(Str(1024 * 1024 + 1, 'a'));
    require(expanded("#if WIN32\n" + text + "\n#endif") == text, "保留原始长文本");
    reject("#define 长 " + text + "\n长", "单行宏展开过大");
    reject("#define 双倍(x) x x\n" + Str("双倍(").repeated(18) + "1" + Str(")").repeated(18),
           "单行宏展开过大");
}
} // namespace
int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    try {
        constants();
        aliases();
        boundaries();
        predicates();
        detection();
        expansionLimits();
        QTextStream(stdout) << Str("宏常量保护、别名、编辑预览与展开限额通过") << Qt::endl;
    } catch (const std::exception &x) {
        QTextStream(stderr) << Str::fromUtf8(x.what()) << Qt::endl;
        return 1;
    }
    return 0;
}
