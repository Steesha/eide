#include "port_test.hpp"

namespace e::test {
void eapiTests() {
    auto api=nativeLibrary("eAPI");
    const QList<int> commands{28,31,32,66,70,72,73,76,77,78,85,86};
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size()==commands.size(),"应用接口源码支持库命令数量");
    const Str file="installed/e/lib/eAPI.fne";
    if(QFileInfo::exists(file)) {
        auto sdk=Library::fromFile(file);
        require(api.guid==sdk.guid && api.major==sdk.major && api.minor==sdk.minor &&
                api.types.value(0)==sdk.types.value(0) && api.typeEnglish.value(0)==sdk.typeEnglish.value(0) &&
                api.enumOrder.value(1)==sdk.enumOrder.value(1) && api.enums.value(1)==sdk.enums.value(1),
                "应用接口原版枚举和成员编号");
        for(int i:commands) {
            auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            require(api.nativeSymbols.contains(i) && api.commands.value(i)==sdk.commands.value(i) &&
                    a.result==b.result && a.args==b.args && a.english==b.english && a.defaults==b.defaults,
                    "应用接口原版命令 "+sdk.commands.value(i));
        }
    }
    auto p=Project::create("eAPI");
    const auto path=p.paths("窗口").first();
    auto form=json(p.files[path]);
    form["组件"]=List{Json{{"名称","按钮1"},{"类型","按钮"},{"左边",20},{"顶边",15},{"宽度",70},{"高度",24}}};
    p.files[path]=dump(form);
    p.files[p.paths("源码").first()]=R"ecc(.版本 2
.支持库 eAPI
.支持库 BmpOperate
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 窗, 整数型
.局部变量 按钮号, 整数型
.局部变量 图, 位图
.局部变量 名称表, 文本型, , "0"
.局部变量 密度, 双精度小数型
窗 ＝ _启动窗口.取窗口句柄 ()
按钮号 ＝ 按钮1.取窗口句柄 ()
_启动窗口.标题 ＝ “应用窗口”
按钮1.标题 ＝ “按钮标题”
设置窗口透明度 (窗, 128)
设置窗口透明度 (窗, )
调试输出 (取窗口标题 (窗), 取窗口标题 (按钮号), 取窗口类名 (按钮号) ≠ “”, 取窗口标题 (-1) ＝ “”, 取窗口类名 (0) ＝ “”)
调试输出 (捕获鼠标 (0), 捕获鼠标 (窗), 捕获鼠标 (按钮号) ＝ 窗, 释放鼠标 (), 释放鼠标 (), 取鼠标所在窗口句柄 () ≥ 0)
调试输出 (#接口常量.像素, #接口常量.英寸, #接口常量.毫米, #接口常量.厘米)
密度 ＝ 屏幕单位转换 (1, #接口常量.英寸, #接口常量.像素)
调试输出 (密度 ＞ 0, 屏幕单位转换 (密度, , #接口常量.英寸), 屏幕单位转换 (2, 1, 2), 屏幕单位转换 (1, 3, 2), 屏幕单位转换 (7.5, , ))
调试输出 (图.创建 (3, 2, 24, 0), 写到文件 (“三乘二.bmp”, 图.取位图数据 ()))
调试输出 (取图片宽度 (“三乘二.bmp”), 取图片高度 (“三乘二.bmp”), 取图片宽度 (“无此图片.bmp”))
写到文件 (“损坏图片.gif”, {1,2,3})
调试输出 (取图片高度 (“损坏图片.gif”))
复制数组 (名称表, 取系统字体列表 ())
调试输出 (取数组成员数 (名称表) ＞ 0)
复制数组 (名称表, 取打印机列表 ())
调试输出 (取数组成员数 (名称表) ≥ 0, 取文本长度 (取默认打印机 ()) ≥ 0)
结束 ()
)ecc";
    expectProject(p,"应用窗口 按钮标题 真 真 真\n0 0 真 真 假 真\n0 1 2 3\n真 1 50.8 10 7.5\n真 真\n3 2 0\n0\n真\n真 真\n");
}
} // namespace e::test
