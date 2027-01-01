#include "port_test.hpp"
#include "port_frames.hpp"

namespace e::test {
void twainTests() {
    auto lib = nativeLibrary("twain");
    require(lib.widgetTypes == QSet<int>{1, 3} && lib.enumOrder.value(2).size() == 9 &&
                lib.props.value(1).size() == 19 && lib.props.value(3).size() == 12,
            "数码、视频设备接口");
    auto file = Str("installed/e/lib/twain.fne");
    if (QFileInfo::exists(file)) {
        auto sdk = Library::fromFile(file);
        require(lib.guid == sdk.guid && lib.major == sdk.major && lib.minor == sdk.minor &&
                    lib.types == sdk.types && lib.typeEnglish == sdk.typeEnglish &&
                    lib.enums == sdk.enums && lib.enumOrder == sdk.enumOrder &&
                    lib.memberEnglish == sdk.memberEnglish,
                "数码设备 SDK 类型");
        for (int owner : {1, 3}) {
            auto event = sdk.events.value(owner).first();
            require(lib.props[owner] == sdk.props[owner] && lib.propTypes[owner] == sdk.propTypes[owner] &&
                        lib.events[owner] == sdk.events[owner] &&
                        lib.eventSignature(owner, event).args == sdk.eventSignature(owner, event).args,
                    "设备属性与事件 " + sdk.types.at(owner - 1));
            for (auto op : sdk.members[owner]) {
                auto a = lib.signatures.value(op), b = sdk.signatures.value(op);
                require(lib.members[owner].contains(op) &&
                            lib.commands.value(op) == sdk.commands.value(op) && a.result == b.result &&
                            a.args == b.args && a.english == b.english && a.defaults == b.defaults,
                        "设备命令编号与签名 " + sdk.commands.value(op));
            }
        }
    }
    auto p = Project::create("本地数码设备");
    auto path = p.paths("窗口").first();
    auto form = json(p.files[path]);
    form["组件"] = List{
        Json{{"名称", "扫描1"}, {"类型", "数码设备"}, {"左边", 8}, {"顶边", 8}, {"宽度", 84}, {"高度", 66}},
        Json{{"名称", "视频1"},
             {"类型", "视频设备"},
             {"左边", 100},
             {"顶边", 8},
             {"宽度", 84},
             {"高度", 66}}};
    p.files[path] = dump(form);
    auto &source = p.files[p.paths("源码").first()];
    source = R"ecc(.版本 2
.支持库 twain
.程序集 窗口程序集1
.子程序 __启动窗口_创建完毕
调试输出 (扫描1.初始化 (), 扫描1.选定来源 (真), 扫描1.选定来源 (假, 1), 扫描1.选定来源 (假, 2))
调试输出 (扫描1.来源总数, 扫描1.来源名称, 扫描1.当前来源, 视频1.来源总数, 视频1.来源名称, 视频1.当前来源)
扫描1.像素类型 ＝ #像素类型.GRAY
扫描1.横向分辨率 ＝ 300
扫描1.纵向分辨率 ＝ 150
扫描1.图像左边 ＝ 1.5
扫描1.图像顶边 ＝ 0.5
扫描1.图像右边 ＝ 4
扫描1.图像底边 ＝ 3
调试输出 (扫描1.像素类型, 扫描1.横向分辨率, 扫描1.纵向分辨率, 扫描1.图像左边, 扫描1.图像顶边, 扫描1.图像右边, 扫描1.图像底边)
调试输出 (扫描1.获取图像 (假), 扫描1.保存到文件 (“无图.bmp”), 视频1.预览 (真), 视频1.视频重叠 (真))
调试输出 (视频1.捕获视频 (真), 视频1.结束捕获 (), 视频1.是否可销毁 (), 视频1.保存为图片 (“无帧.bmp”))
调试输出 (取字节集长度 (视频1.压缩一帧图像 ({1, 2, 3})), 寻找文本 (视频1.错误信息, “WMV9”, , ) ＞ 0)
调试输出 (取字节集长度 (视频1.解压缩一帧图像 ({1, 2, 3})), 视频1.填充一帧图像 ({1, 2, 3}))
结束 ()
)ecc";
    expectProject(p, "真 1 1 -1\n1 本地图像文件 1 1 本地视频文件 1\n1 300 150 1.5 0.5 4 3\n"
                     "假 假 假 假\n假 假 真 假\n0 真\n0 假\n");
    // The old SDK has no way to pass a local source path or pick a portable
    // frame codec without a modal dialog. Exercise both native additions with
    // a generated bitmap and a silent two-frame AVI.
    source = Str(R"ecc(.版本 2
.支持库 twain
.程序集 窗口程序集1
.程序集变量 帧数, 整数型
.程序集变量 原图, 字节集
.程序集变量 当前帧, 字节集
.程序集变量 图宽, 整数型
.程序集变量 图高, 整数型
.程序集变量 已保存, 逻辑型
.子程序 __启动窗口_创建完毕
.局部变量 帧, 字节集
.局部变量 解压, 字节集
写到文件 (“双色.avi”, %1)
调试输出 (视频1.打开本地视频 (“双色.avi”), 视频1.保存为图片 (“首帧.bmp”))
调试输出 (扫描1.打开本地图像 (“首帧.bmp”), 扫描1.获取图像 (假))
调试输出 (图宽, 图高, 已保存, 原图 ＝ 读入文件 (“扫描.bmp”), 取字节集左边 (原图, 2) ＝ {66, 77})
扫描1.图像右边 ＝ 扫描1.图像右边 ÷ 2
扫描1.纵向分辨率 ＝ 扫描1.纵向分辨率 × 2
扫描1.像素类型 ＝ #像素类型.黑白
调试输出 (扫描1.获取图像 (假), 图宽, 图高)
调试输出 (视频1.指定帧压缩格式 (“WMV9”), 视频1.指定帧压缩格式 (“PNG”))
帧 ＝ 视频1.压缩一帧图像 (读入文件 (“首帧.bmp”))
解压 ＝ 视频1.解压缩一帧图像 (帧)
调试输出 (取字节集左边 (帧, 4) ＝ {137, 80, 78, 71}, 解压 ＝ 读入文件 (“首帧.bmp”), 视频1.填充一帧图像 (帧))
调试输出 (视频1.预览 (真, 50), 视频1.捕获视频 (假, “保存.avi”, 250))
调试输出 (帧数, 当前帧 ＝ 解压, 视频1.是否可销毁 ())
调试输出 (视频1.结束捕获 (), 视频1.预览 (假), 视频1.是否可销毁 (), 视频1.打开本地视频 (“保存.avi”))
调试输出 (视频1.保存为图片 (“回读.bmp”), 读入文件 (“回读.bmp”) ＝ 解压)
调试输出 (视频1.打开本地视频 (“缺失.avi”), 扫描1.打开本地图像 (“缺失.bmp”))
结束 ()

.子程序 _扫描1_图片传送完毕
.参数 图片, 字节集
.参数 图片宽度, 整数型
.参数 图片高度, 整数型
图宽 ＝ 图片宽度
图高 ＝ 图片高度
原图 ＝ 图片
已保存 ＝ 扫描1.保存到文件 (“扫描.bmp”)

.子程序 _视频1_收到一帧数据后
.参数 图片, 字节集
帧数 ＝ 帧数 ＋ 1
当前帧 ＝ 图片
)ecc")
                 .arg(solidFrames())
                 .toUtf8();
    expectNative(
        p,
        "真 真\n真 真\n2 2 真 真 真\n真 1 4\n假 真\n真 真 真\n真 真\n1 真 假\n真 真 真 真\n真 真\n假 假\n");
    try {
        encodeLegacy(p, {});
    } catch (const Error &e) {
        require(e.message.contains("扩展命令"), "数码设备原生扩展导出诊断 " + e.message);
        return;
    }
    fail("原版数码设备没有无对话框打开本地文件的命令");
}
} // namespace e::test
