#include "port_test.hpp"

namespace e::test {
void scriptTests() {
    auto lib = nativeLibrary("script");
    require(lib.widgetTypes == QSet<int>{1} && lib.members.value(1) == QVector<int>({0, 1, 2, 3}) &&
                lib.constantValues.value("无超时") == -1 && lib.signatures.value(3).variadic,
            "脚本组件命令表");
    auto file = Str("installed/e/lib/script.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.commands == sdk.commands && lib.memberEnglish == sdk.memberEnglish &&
                    lib.props == sdk.props && lib.propTypes == sdk.propTypes &&
                    lib.constants == sdk.constants && lib.constantEnglish == sdk.constantEnglish &&
                    lib.constantValues == sdk.constantValues,
                "脚本组件 SDK 属性及常量");
        for (int op : sdk.members.value(1)) {
            auto a = lib.signatures.value(op), b = sdk.signatures.value(op);
            require(a.args == b.args && a.result == b.result && a.english == b.english &&
                        a.variadic == b.variadic && a.abi->flags == b.abi->flags,
                    "脚本命令 " + sdk.commands.value(op));
        }
    }
    auto p = Project::create("脚本标量运算");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "脚本组件1"}, {"类型", "脚本组件"}, {"可视", false}, {"宽度", 24}, {"高度", 24}},
        Json{{"名称", "脚本组件2"}, {"类型", "脚本组件"}, {"可视", false}, {"宽度", 24}, {"高度", 24}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 script
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
调试输出 (脚本组件1.语言, 脚本组件1.超时, 脚本组件1.计算表达式 (“1 < 2”), 脚本组件1.计算表达式 (“3 > 5”), 脚本组件1.计算表达式 (“1+2*3”))
调试输出 (脚本组件1.执行 (“var k=1; function plus(a,b){return a+b+k}”))
调试输出 (脚本组件1.运行 (“plus”, 2, 3))
调试输出 (脚本组件1.执行 (“k=k+1”))
调试输出 (脚本组件1.执行 (“”))
调试输出 (脚本组件1.计算表达式 (“k”), 脚本组件2.计算表达式 (“typeof k”))
调试输出 (脚本组件1.执行 (“function tag(s,flag,n){return flag?s.toUpperCase()+n:s} function zero(){return 0}”))
调试输出 (脚本组件1.运行 (“tag”, “abc”, 真, 2.5), 脚本组件1.运行 (“zero”), 脚本组件1.计算表达式 (“plus(Math.sqrt(16),Math.pow(2,3))”))
调试输出 (脚本组件1.执行 (“function sum(n){var a=0;for(var i=1;i<=n;i++){if(i==3)continue;a+=i}return a}”))
调试输出 (脚本组件1.运行 (“sum”, 5), 脚本组件1.计算表达式 (“'abc'.lastIndexOf('b')”), 脚本组件1.计算表达式 (“parseInt('1F',16)+parseFloat('2.5cm')”))
脚本组件1.超时 ＝ #无超时
调试输出 (脚本组件1.执行 (“k=8;while(true){}”))
调试输出 (脚本组件1.错误信息 ≠ “Error: , ; in line 0”, 脚本组件1.计算表达式 (“k”))
调试输出 (脚本组件1.执行 (“function f(){return f()} f()”), 脚本组件1.执行 (“var s='a';while(true){s=s+s}”))
脚本组件1.清除 ()
调试输出 (脚本组件1.错误信息)
调试输出 (脚本组件1.运行 (“plus”, 2, 3) ＝ “”, 脚本组件1.计算表达式 (“typeof k”))
脚本组件1.语言 ＝ “VBScript”
脚本组件1.超时 ＝ 250
调试输出 (脚本组件1.语言, 脚本组件1.超时, 脚本组件1.计算表达式 (“Sqr(16) + 2^3”), 脚本组件1.计算表达式 (“Not 1=2”))
调试输出 (脚本组件1.执行 (“Option Explicit:Dim k:k=1:Sub Inc(n):k=k+n:End Sub:Function GetK():GetK=k:End Function”))
调试输出 (脚本组件1.运行 (“INC”, 4) ＝ “”)
调试输出 (脚本组件1.运行 (“getk”), 脚本组件1.执行 (“Function Total(n):Dim i,v:v=0:For i=1 To n:v=v+i:Next:Total=v:End Function”))
调试输出 (脚本组件1.运行 (“total”, 5), 脚本组件1.计算表达式 (“total(3)+K”))
调试输出 (脚本组件1.执行 (“Function 文本组合(s,n):If n>0 Then 文本组合=UCase(Left(s,n)) & Mid(s,n+1) Else 文本组合=Trim(s):End Function”))
调试输出 (脚本组件1.运行 (“文本组合”, “abcdef”, 3), 脚本组件1.运行 (“文本组合”, “ 乙 ”, 0))
调试输出 (脚本组件1.执行 (“Do While k>3:k=k-1:Loop”))
调试输出 (脚本组件1.计算表达式 (“k”), 脚本组件1.计算表达式 (“1/0”) ＝ “”)
调试输出 (脚本组件1.错误信息 ≠ “Error: , ; in line 0”)
结束 ()
)ecc";
    expectProject(p, "JScript -1 -1 0 7\n真\n6\n真\n真\n3 undefined\n真\nABC2.5 0 15\n真\n12 1 33.5\n"
                     "假\n真 3\n假 假\nError: , ; in line 0\n真 undefined\nVBScript 250 12 -1\n真\n真\n"
                     "5 真\n15 11\n真\nABCdef 乙\n真\n3 真\n真\n");
}
} // namespace e::test
