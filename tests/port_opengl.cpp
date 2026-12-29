#include "port_test.hpp"

namespace e::test {
void openglTests() {
    const auto api=nativeLibrary("OPenGL");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size()==126 &&
            api.constants.size()==166 && api.props.value(1).size()==26,"OPenGL 原生接口数量");
    const Str file="installed/e/lib/OPenGL.fne";
    if(QFileInfo::exists(file)) {
        const auto sdk=Library::fromFile(file);
        require(api.guid==sdk.guid && api.major==sdk.major && api.minor==sdk.minor &&
                api.types==sdk.types && api.typeEnglish==sdk.typeEnglish &&
                api.props.value(1)==sdk.props.value(1) && api.propTypes.value(1)==sdk.propTypes.value(1) &&
                api.memberEnglish.value(1)==sdk.memberEnglish.value(1),"OPenGL 原版像素格式成员及顺序");
        require(api.constants==sdk.constants && api.constantValues==sdk.constantValues &&
                api.constantEnglish==sdk.constantEnglish,"OPenGL 原版常量及英文别名");
        for(int i=0;i<126;++i) {
            auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            require(api.nativeSymbols.contains(i) && api.commands.value(i)==sdk.commands.value(i) &&
                    a.result==b.result && a.args==b.args && a.english==b.english && a.defaults==b.defaults,
                    "OPenGL 原版命令 "+sdk.commands.value(i));
        }
    }
    auto p=Project::create("OPenGL");
    auto path=p.paths("窗口").first();
    auto form=json(p.files[path]);
    form["组件"]=List{Json{{"名称","画板1"},{"类型","画板"},{"左边",10},{"顶边",10},{"宽度",128},{"高度",128}}};
    p.files[path]=dump(form);
    p.files[p.paths("源码").first()]=R"ecc(.版本 2
.支持库 OPenGL
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
.局部变量 组件号, 整数型
.局部变量 设备, 整数型
.局部变量 环境, 整数型
.局部变量 像素格式, 像素格式
.局部变量 编号, 整数型
.局部变量 纹理, 整数型
.局部变量 纹理表, 整数型, , "2"
.局部变量 选择结果, 整数型, , "0"
.局部变量 命中, 整数型
.局部变量 x, 双精度小数型
.局部变量 y, 双精度小数型
.局部变量 z, 双精度小数型
组件号 ＝ 画板1.取窗口句柄 ()
设备 ＝ 取任意设备句柄 (组件号)
像素格式.大小 ＝ 40
像素格式.版本 ＝ 1
像素格式.标志 ＝ 位或 (#GL_画入窗口的像素格式, #GL_双缓存像素格式, #GL_支持OPENGL像素格式)
像素格式.色彩深度 ＝ 24
像素格式.cDepthBits ＝ 32
像素格式.cStencilBits ＝ 8
编号 ＝ 选择像素格式 (设备, 像素格式)
调试输出 (取任意设备句柄 (-1), 设备 ＞ 0, 编号, 置像素格式 (设备, 编号, 像素格式))
环境 ＝ 创建着色描述表 (设备)
调试输出 (环境 ＞ 0, 置当前着色描述表 (设备, 环境))
设置视口 (0, 0, 128, 128)
选择矩阵模式 (#GL_投影矩阵)
矩阵复位 ()
创建正投影 (-1, 1, -1, 1, -1, 1)
选择矩阵模式 (#GL_观察矩阵)
矩阵复位 ()
矩阵入栈 ()
坐标平移 (0.5, , )
坐标缩放 (, , )
调试输出 (到屏幕坐标 (0, 0, 0, x, y, z))
调试输出 (x, z, 到空间坐标 (x, y, z, x, y, z))
调试输出 (x, y, z)
矩阵出栈 ()
矩阵出栈 ()
调试输出 (取错误信息文本 (), 取错误信息文本 () ＝ “”)
清除颜色缓存 ()
清除深度缓存 ()
清除缓存 (位或 (#GL_颜色缓存位, #GL_深度缓存位))
设置光照模式 (#GL_双面光模式, 1)
设置光源参数 (#GL_零号光源, #GL_光源位置, {0, 0, 1, 0})
设置材质 (#GL_正面, #GL_漫反射光, {1, 0.5, 0, 1})
设置雾 (#GL_雾密度, 0.1)
生成纹理号 (1, 纹理)
绑定纹理号 (#GL_二维纹理, 纹理)
纹理控制 (#GL_二维纹理, #GL_放大纹理滤波, #GL_线性)
调试输出 (纹理 ＞ 0, 是否存在纹理号 (纹理), 定义二维纹理图片 (, 4, 1, 1, #GL_红绿蓝混合通道分量, {255, 0, 0, 255}))
生成纹理号 (2, 纹理表)
调试输出 (纹理表 [1] ≠ 纹理表 [2], 删除纹理号 (, 纹理表), 删除纹理号 (1, 纹理))
编号 ＝ 生成列表号 (1)
开始创建列表 (编号, #GL_编译列表)
设置颜色 (1, 0, 0)
画矩形 (-0.8, -0.8, 0.8, 0.8)
停止创建列表 ()
调试输出 (是否存在列表 (编号), 调用列表 (编号), 交换缓存 (设备))
调试输出 (删除列表列 (编号, 1), 是否存在列表 (编号), 取错误信息文本 () ＝ “”)
命中 ＝ 进入选择模式 (64, 64, 12, 12, ＆画图元, 选择结果)
调试输出 (命中, 取数组成员数 (选择结果))
.如果真 (取数组成员数 (选择结果) ＝ 4)
    调试输出 (选择结果 [1], 选择结果 [4])
.如果真结束
调试输出 (置当前着色描述表 (0, 0), 删除着色描述表 (环境), 释放设备句柄 (组件号, 设备))
调试输出 (创建着色描述表 (设备), 释放设备句柄 (组件号, 设备))
结束 ()
.子程序 画图元
清空名字栈 ()
名字入栈 (17)
画矩形 (-0.5, -0.5, 0.5, 0.5)
名字出栈 ()
)ecc";
    expectProject(p,"0 真 1 真\n真 真\n真\n96 0.5 真\n0 0 0\n堆栈下溢 真\n真 真 真\n真 2 1\n"
                    "真 真 真\n真 假 真\n1 4\n1 17\n真 真 1\n0 0\n");
    auto offscreen=Project::create("离屏绘图",false);
    offscreen.files[offscreen.paths("源码").first()]=R"ecc(.版本 2
.支持库 OPenGL
.支持库 ePlatform
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 设备, 整数型
.局部变量 环境, 整数型
.局部变量 网, 双精度小数型, , "12"
设备 ＝ 平台离屏设备 (64, 64)
环境 ＝ 创建着色描述表 (设备)
调试输出 (平台离屏设备 (65536, 65536), 置当前着色描述表 (设备, 环境))
清除颜色缓存 (0, 0, 1, 1)
清除缓存 (位或 (#GL_颜色缓存位, #GL_深度缓存位, #GL_模板缓存位))
启用功能 (#GL_深度测试)
设置颜色 (1, 0, 0)
三角形 (0)
设置颜色 (0, 1, 0)
三角形 (0.5)
调试输出 (平台读取图形像素 (32, 32), 平台读取图形像素 (0, 62), 平台读取图形像素 (-1, 5))
三角形 (-0.5)
调试输出 (平台读取图形像素 (32, 32))
停用功能 (#GL_深度测试)
启用功能 (#GL_裁剪测试)
矩形剪切 (0, 0, 16, 16)
清除缓存 (#GL_颜色缓存位)
停用功能 (#GL_裁剪测试)
调试输出 (平台读取图形像素 (32, 32), 平台读取图形像素 (8, 8))
启用功能 (#GL_混合测试)
混合测试 (#GL_源值通道比例, #GL_源值通道比例反)
设置颜色 (1, 0, 0, 0.5)
画矩形 (-1, -1, 1, 1)
停用功能 (#GL_混合测试)
调试输出 (平台读取图形像素 (32, 32))
设置颜色 (1, 0, 1)
创建实心正方体 (1)
调试输出 (平台读取图形像素 (32, 32))
网 ＝ {-1, -1, 0, 1, -1, 0, -1, 1, 0, 1, 1, 0}
启用功能 (#GL_曲面坐标)
设置颜色 (1, 1, 1)
调试输出 (设置曲面控制点 (0, 1, 2, 0, 1, 网))
设置曲面等分网格 (4, 0, 1, 4, 0, 1)
画曲面 (#GL_面, 0, 4, 0, 4)
调试输出 (平台读取图形像素 (32, 32), 取错误信息文本 () ＝ “”)
调试输出 (置当前着色描述表 (0, 0), 删除着色描述表 (环境), 释放设备句柄 (0, 设备))
返回 (0)
.子程序 三角形
.参数 深度, 双精度小数型
开始画 (#GL_三角形)
设置点 (-1, -1, 深度)
设置点 (1, -1, 深度)
设置点 (0, 1, 深度)
停止画 ()
)ecc";
    expectNative(offscreen,"0 真\n255 16711680 -1\n65280\n65280 16711680\n32896\n16711935\n4\n16777215 真\n真 真 1\n");
}
} // namespace e::test
