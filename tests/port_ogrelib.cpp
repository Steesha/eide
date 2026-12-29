#include "port_test.hpp"

namespace e::test {
void ogrelibTests() {
    auto api=nativeLibrary("ogrelib");
    require(!api.sourceProject.isEmpty() && api.types.size()==69 &&
            api.nativeSymbols.size()+api.unavailableCommands.size()==311,
            "三维绘图公开接口数量");
    const Str file="installed/e/lib/ogrelib.fne";
    if(QFileInfo::exists(file)) {
        auto sdk=Library::fromFile(file);
        require(api.guid==sdk.guid && api.types==sdk.types && api.typeEnglish==sdk.typeEnglish &&
                api.enums==sdk.enums && api.enumOrder==sdk.enumOrder,"三维绘图类型及枚举编号");
        for(int i=1;i<=api.types.size();++i) if(!sdk.props.value(i).join("").isEmpty())
            require(api.props.value(i)==sdk.props.value(i) && api.propTypes.value(i)==sdk.propTypes.value(i),
                    "三维绘图字段 "+api.types.at(i-1));
        for(auto i:api.nativeSymbols.keys()) {
            auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            auto owner=api.sourceOwners.value(i);
            require((!owner || sdk.members.value(owner).contains(i)) && api.commands.value(i)==sdk.commands.value(i) &&
                    a.result==b.result && a.args==b.args && a.english==b.english && a.defaults==b.defaults,
                    Str("三维绘图原型 %1 %2").arg(i).arg(sdk.commands.value(i)));
        }
    }
    // The scene is entirely synthetic and uses a left-handed coordinate
    // system with row vectors, a D3D viewport and homogeneous coordinates.
    expectRun("ogrelib",R"ecc(
.局部变量 甲, 三维向量
.局部变量 乙, 三维向量
.局部变量 丙, 三维向量
.局部变量 丁, 四维向量
.局部变量 单位, 变换矩阵
.局部变量 移动, 变换矩阵
.局部变量 缩放, 变换矩阵
.局部变量 变换, 变换矩阵
.局部变量 投影, 变换矩阵
.局部变量 视口, 视见区
.局部变量 面, 平面
.局部变量 旋转, 四元数
.局部变量 光, 灯光
甲.X ＝ 3
甲.Y ＝ 4
乙.Y ＝ 2
丙 ＝ 甲.求叉乘 (乙)
调试输出 (甲.取向量长度 (), 甲.求点乘 (乙), 丙.X, 丙.Y, 丙.Z)
丙 ＝ 甲.线形内插值 (乙, 0.5)
调试输出 (丙.X, 丙.Y, 丙.Z)
丙 ＝ 甲
丙.X ＝ 50
调试输出 (甲.X, 丙.X, 合成颜色 (255, 255, 0, 0), 浮点型到整型 (1))
单位 ＝ 单位.建单位矩阵 ()
移动 ＝ 单位.建平移矩阵 (1, 2, 3)
缩放 ＝ 单位.建缩放矩阵 (2, 3, 4)
变换 ＝ 缩放.矩阵相乘 (移动)
丙 ＝ 甲.变换坐标 (变换)
调试输出 (单位.是否为单位矩阵 (), 变换.求行列式值 (), 丙.X, 丙.Y, 丙.Z)
丙 ＝ 甲.标准变换向量 (移动)
丁 ＝ 甲.变换向量 (移动)
调试输出 (丙.X, 丙.Y, 丙.Z, 丁.X, 丁.Y, 丁.Z, 丁.W)
变换 ＝ 移动.求逆矩阵 ()
丁 ＝ 丁.变换向量 (变换)
调试输出 (丁.X, 丁.Y, 丁.Z, 丁.W)
视口.宽度 ＝ 640
视口.高度 ＝ 480
视口.最大变换值 ＝ 1
投影 ＝ 单位.建正交投影矩阵 (8, 8, 0, 8)
丙 ＝ 甲.到屏幕空间 (视口, 投影, 单位, 单位)
调试输出 (丙.X, 丙.Y, 丙.Z)
丙 ＝ 丙.到对象空间 (视口, 投影, 单位, 单位)
调试输出 (丙.X, 丙.Y, 丙.Z)
面.创建平面 (乙, 乙)
变换 ＝ 单位.建平面反射矩阵 (面)
丙 ＝ 甲.变换坐标 (变换)
调试输出 (面.求点乘三维向量 (乙), 面.求点乘三维向量 (甲), 丙.X, 丙.Y, 丙.Z)
旋转.W ＝ 1
变换 ＝ 单位.建仿射变换矩阵 (2, , 旋转, 乙)
丙 ＝ 甲.变换坐标 (变换)
调试输出 (丙.X, 丙.Y, 丙.Z, #设备常量.三角形列, #变换状态.世界变换矩阵)
光.漫射光颜色.红色 ＝ 1
光.方向.Z ＝ 2
调试输出 (光.漫射光颜色.红色, 光.方向.Z)
返回 (0)
)ecc","5 8 0 0 6\n1.5 3 0\n3 50 -65536 1065353216\n真 24 7 14 3\n"
      "3 4 0 4 6 3 1\n3 4 0 1\n560 0 0\n3 4 0\n0 4 3 0 0\n6 10 0 4 256\n1 2\n");
}
} // namespace e::test
