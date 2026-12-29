#include "port_test.hpp"

namespace e::test {
void imageconvertTests() {
    const auto api=nativeLibrary("eImgConverter");
    require(!api.sourceProject.isEmpty() && api.nativeSymbols.size()==10 && api.commands.size()==10,
            "图像格式转换支持库的十个源码命令");
    const Str sdkFile="installed/e/lib/eImgConverter.fne";
    if(QFileInfo::exists(sdkFile)) {
        const auto sdk=Library::fromFile(sdkFile);
        require(api.guid==sdk.guid && api.major==sdk.major && api.minor==sdk.minor &&
                api.commands==sdk.commands && api.group==sdk.group,"图像格式转换原版命令顺序与库版本");
        for(int i=0;i<sdk.commands.size();++i) {
            const auto a=api.signatures.value(i),b=sdk.signatures.value(i);
            const auto name=sdk.commands[i];
            require(a.result==b.result && a.args==b.args && a.english==b.english &&
                    a.defaults==b.defaults && a.variadic==b.variadic && api.nativeSymbols.contains(i) &&
                    api.implementations.value(i).line>0 && a.abi && b.abi && a.abi->result==b.abi->result &&
                    a.abi->parameters.size()==b.abi->parameters.size(),"图像转换 SDK 原型 "+name);
            for(int j=0;j<a.abi->parameters.size();++j) {
                const auto x=a.abi->parameters[j],y=b.abi->parameters[j];
                // The SDK stores defaults as flag 1. Source libraries use
                // optional arguments (flag 2) and the separate defaults map.
                require(x.type==y.type && (x.flags&~Id(3))==(y.flags&~Id(3)) &&
                        bool(x.flags&3)==bool(y.flags&3),"图像转换 SDK 参数 "+name+" "+a.args.value(j));
            }
        }
    }
    expectRun("eImgConverter BmpOperate",R"ecc(.局部变量 图, 位图
.局部变量 数据, 字节集
.局部变量 点阵, 字节集
.局部变量 状态, 整数型
图.创建 (3, 2, 24, 0)
图.置某点颜色 (0, 0, 255)
图.置某点颜色 (1, 0, 65280)
图.置某点颜色 (2, 0, 16711680)
图.置某点颜色 (1, 1, 16777215)
调试输出 (写到文件 (“原图.bmp”, 图.取位图数据 ()), 转换到PNG (“原图.bmp”, “结果.png”))
数据 ＝ 读入文件 (“结果.png”)
调试输出 (取字节集左边 (数据, 8) ＝ {137,80,78,71,13,10,26,10}, 取字节集中间 (数据, 25, 2) ＝ {8,2})
调试输出 (转换到PCX (“结果.png”, “图.pcx”), 转换到SGI (“图.pcx”, “图.sgi”), 转换到PIC (“图.sgi”, “图.pic”), 转换到BMP (“图.pic”, “终点.bmp”))
调试输出 (取字节集左边 (读入文件 (“图.pcx”), 4) ＝ {10,5,1,8}, 取字节集中间 (读入文件 (“图.pcx”), 66, 3) ＝ {3,4,0})
调试输出 (取字节集左边 (读入文件 (“图.sgi”), 12) ＝ {1,218,0,1,0,3,0,3,0,2,0,3}, 取字节集中间 (读入文件 (“图.sgi”), 513, 6) ＝ {0,255,0,255,0,0})
调试输出 (取字节集左边 (读入文件 (“图.pic”), 4) ＝ {83,128,246,52}, 取字节集中间 (读入文件 (“图.pic”), 89, 8) ＝ {80,73,67,84,0,3,0,2})
调试输出 (图.载入文件 (“终点.bmp”), 图.取位深度 (), 图.取某点颜色 (0, 0), 图.取某点颜色 (2, 0), 图.取某点颜色 (1, 1))
调试输出 (转换到PPM (“原图.bmp”, “彩色.ppm”), 转换到PGM (“原图.bmp”, “灰度.pgm”), 转换到PBM (“原图.bmp”, “黑白.pbm”))
调试输出 (读入文件 (“彩色.ppm”) ＝ {80,54,10,51,32,50,10,50,53,53,10,255,0,0,0,255,0,0,0,255,0,0,0,255,255,255,0,0,0})
调试输出 (读入文件 (“灰度.pgm”) ＝ {80,53,10,51,32,50,10,50,53,53,10,76,150,29,0,255,0})
调试输出 (读入文件 (“黑白.pbm”) ＝ {80,49,10,51,32,50,10,49,32,48,32,49,10,49,32,48,32,49,10})
调试输出 (转换到PPM (“结果.png”, “文本.ppm”, 假), 转换到PGM (“结果.png”, “文本.pgm”, 假))
调试输出 (取字节集左边 (读入文件 (“文本.ppm”), 3) ＝ {80,51,10}, 取字节集左边 (读入文件 (“文本.pgm”), 3) ＝ {80,50,10})
调试输出 (转换到PNG (“原图.bmp”, “结果.png”, 32), 数据 ＝ 读入文件 (“结果.png”), 转换到BMP (“不存在.bmp”, “目标.bmp”))
调试输出 (转换到JPG (“原图.bmp”, “目标.jpg”, , 101), 转换到JPG (“原图.bmp”, “目标.jpg”, , 75, , -1), 转换到PNG (“原图.bmp”, “空目录/无.png”))
写到文件 (“错误.pcx”, {10,5,1,8})
调试输出 (转换到BMP (“错误.pcx”, “结果.png”), 数据 ＝ 读入文件 (“结果.png”))
调试输出 (转换到JPG (“原图.bmp”, “结果.png”, , 0), 转换到JPG (“原图.bmp”, “结果.png”, , , 假, 101), 转换到PNG (“原图.bmp”, “结果.png”, 0), 数据 ＝ 读入文件 (“结果.png”))
调试输出 (转换到JPG (“不存在.bmp”, “目标.jpg”, 假, 1, 假, 0), 转换到JPG (“不存在.bmp”, “目标.jpg”, 真, 100, 真, 100), 转换到PNG (“不存在.bmp”, “目标.png”, 24))
状态 ＝ 转换到JPG (“原图.bmp”, “默认.jpg”)
调试输出 (状态 ＝ 1 或 状态 ＝ -4, 状态 ＝ 转换到JPG (“原图.bmp”, “显式.jpg”, 假, 75, 真, 0), 读入文件 (“默认.jpg”) ＝ 读入文件 (“显式.jpg”))
状态 ＝ 转换到TIF (“原图.bmp”, “默认.tif”)
.如果 (状态 ＝ 1)
    调试输出 (转换到BMP (“默认.tif”, “默认.bmp”) ＝ 1 且 图.载入文件 (“默认.bmp”), 图.取某点颜色 (0, 0) ＝ 255)
.否则
    调试输出 (状态 ＝ -4, 取字节集长度 (读入文件 (“默认.tif”)) ＝ 0)
.如果结束
状态 ＝ 转换到JPG (“原图.bmp”, “结果.jpg”, 真, 90, 真, 30)
.如果 (状态 ＝ 1)
    调试输出 (取字节集左边 (读入文件 (“结果.jpg”), 2) ＝ {255,216}, 转换到BMP (“结果.jpg”, “还原.bmp”) ＝ 1)
.否则
    调试输出 (状态 ＝ -4, 取字节集长度 (读入文件 (“结果.jpg”)) ＝ 0)
.如果结束
状态 ＝ 转换到TIF (“原图.bmp”, “结果.tif”, 真)
.如果 (状态 ＝ 1)
    调试输出 (转换到BMP (“结果.tif”, “灰.bmp”) ＝ 1 且 图.载入文件 (“灰.bmp”), 图.取某点颜色 (0, 0) ＝ 5000268)
.否则
    调试输出 (状态 ＝ -4, 取字节集长度 (读入文件 (“结果.tif”)) ＝ 0)
.如果结束
数据 ＝ {10,5,1,8,0,0,0,0,2,0,0,0} ＋ 取空白字节集 (53) ＋ {1,4,0,1,0} ＋ 取空白字节集 (58)
点阵 ＝ {0,1,2,0,12,255,0,0,0,255,0,0,0,255} ＋ 取空白字节集 (759)
写到文件 (“索引.pcx”, 数据 ＋ 点阵)
调试输出 (转换到BMP (“索引.pcx”, “索引.bmp”), 图.载入文件 (“索引.bmp”), 图.取宽度 (), 图.取某点颜色 (1, 0))
数据 ＝ {1,218,1,1,0,3,0,2,0,1,0,3,0,0,0,0,0,0,0,255} ＋ 取空白字节集 (492)
点阵 ＝ {0,0,2,24,0,0,2,28,0,0,2,32,0,0,0,4,0,0,0,4,0,0,0,3,130,255,0,0,130,0,255,0,2,0,0}
写到文件 (“压缩.sgi”, 数据 ＋ 点阵)
调试输出 (转换到BMP (“压缩.sgi”, “压缩.bmp”), 图.载入文件 (“压缩.bmp”), 图.取某点颜色 (0, 0), 图.取某点颜色 (1, 0))
数据 ＝ 取字节集左边 (读入文件 (“图.pic”), 106) ＋ {2,224,2,255,0,0,0,255,0,0,0,255,130,0,0,255}
写到文件 (“压缩.pic”, 数据)
调试输出 (转换到BMP (“压缩.pic”, “压缩.bmp”), 图.载入文件 (“压缩.bmp”), 图.取某点颜色 (0, 0), 图.取某点颜色 (1, 1))
数据 ＝ 取空白字节集 (2048) ＋ 到字节集 (“PCD_IPI”) ＋ 取空白字节集 (194553)
点阵 ＝ 取重复字节集 (1536, {100}) ＋ 取重复字节集 (384, {156}) ＋ 取重复字节集 (384, {137})
写到文件 (“相片.pcd”, 数据 ＋ 取重复字节集 (256, 点阵))
调试输出 (转换到BMP (“相片.pcd”, “相片.bmp”), 图.载入文件 (“相片.bmp”), 图.取宽度 (), 图.取高度 (), 图.取某点颜色 (767, 511))
返回 (0))ecc",
        "真 1\n真 真\n1 1 1 1\n真 真\n真 真\n真 真\n真 24 255 16711680 16777215\n"
        "1 1 1\n真\n真\n真\n1 1\n真 真\n-7 真 -1\n-7 -7 -4\n-3 真\n-7 -7 -7 真\n-1 -1 -1\n真 真 真\n真 真\n真 真\n真 真\n"
        "1 真 3 65280\n1 真 255 65280\n1 真 255 16711680\n1 真 768 512 8947848\n");
    // Exercise the shared primitive directly. The legacy library exposes only
    // the ten converters and must never need an ePlatform reference to run.
    auto p=Project::create("图像转码参数",false);
    p.files[p.paths("源码").first()]=R"ecc(.版本 2
.支持库 BmpOperate
.支持库 ePlatform
.程序集 主程序
.子程序 _启动子程序, 整数型
.局部变量 图, 位图
.局部变量 原图, 字节集
图.创建 (3, 2, 24, 0)
图.置某点颜色 (0, 0, 255)
原图 ＝ 图.取位图数据 ()
写到文件 (“测试.bmp”, 原图)
调试输出 (平台图像文件转码 (“测试.bmp”, “测试.bmp”, “P6”, 真, 0, 假, 0), 平台图像文件转码 (“测试.bmp”, “测试.bmp”, “P4”, 假, 0, 假, 0))
调试输出 (平台图像文件转码 (“测试.bmp”, “测试.bmp”, “JPEG”, 假, 0, 假, 0), 平台图像文件转码 (“测试.bmp”, “测试.bmp”, “JPEG”, 假, 75, 真, 101))
调试输出 (平台图像文件转码 (“测试.bmp”, “测试.bmp”, “PCX”, 假, 0, 真, 0), 平台图像文件转码 (“测试.bmp”, “测试.bmp”, “TIFF”, 真, 0, 假, 1), 读入文件 (“测试.bmp”) ＝ 原图)
调试输出 (平台图像文件转码 (“测试.bmp”, “测试.bmp”, “P6”, 假, 0, 假, 0), 取字节集左边 (读入文件 (“测试.bmp”), 14) ＝ {80,54,10,51,32,50,10,50,53,53,10,255,0,0})
返回 (0)
)ecc";
    expectNative(p,"-7 -7\n-7 -7\n-7 -7 真\n1 真\n");
}
} // namespace e::test
