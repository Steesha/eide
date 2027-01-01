#include "../libs/catalog.hpp"

namespace e::catalog {
Library captureLibrary() {
    Catalog c("twain", "730FA7B73AAB409a8554F9553CF2DD87", "数码设备支持库", 2, 0, 20);
    c.types = QStringList{"数码设备", "像素类型", "视频设备"};
    c.typeEnglish = {{0, "TwainControl"}, {1, "PelsType"}, {2, "capControl"}};
    c.widgetTypes = {1, 3};
    for (int owner : {1, 3}) {
        c.props[owner] = QStringList{"左边", "顶边",     "宽度",     "高度",     "标记",     "可视",
                                     "禁止", "鼠标指针", "来源总数", "来源名称", "当前来源", "错误信息"};
        c.propTypes[owner] = QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型",
                                         "逻辑型", "字节集", "整数型", "文本型", "整数型", "文本型"};
        c.memberEnglish[owner] = {{"左边", "left"},
                                  {"顶边", "top"},
                                  {"宽度", "width"},
                                  {"高度", "height"},
                                  {"标记", "tag"},
                                  {"可视", "visible"},
                                  {"禁止", "disable"},
                                  {"鼠标指针", "MousePointer"},
                                  {"来源总数", "SourceCount"},
                                  {"来源名称", "SourceName"},
                                  {"当前来源", "SourceNo"},
                                  {"错误信息", "ErrorText"}};
    }
    auto extra = [&](const char *name, const char *alias, const char *type = "整数型") {
        c.props[1] << name;
        c.propTypes[1] << type;
        c.memberEnglish[1][name] = alias;
    };
    extra("像素类型", "PixelType");
    extra("横向分辨率", "ResulotionX");
    extra("图像顶边", "ImageTop", "双精度小数型");
    extra("图像底边", "ImageBottom", "双精度小数型");
    extra("图像左边", "ImageLeft", "双精度小数型");
    extra("图像右边", "ImageRight", "双精度小数型");
    extra("纵向分辨率", "ResulotionY");
    c.enumOrder[2] = QStringList{"黑白", "GRAY", "RGB", "PALETTE", "CMY", "CMYK", "YUV", "YUVK", "CIEXYZ"};
    for (int i = 0; i < c.enumOrder[2].size(); ++i) {
        auto name = c.enumOrder[2][i];
        c.enums[2][name] = i;
        c.memberEnglish[2][name] = i ? name : Str("BW");
    }
    c.events[1] << "图片传送完毕";
    c.events[3] << "收到一帧数据后";
    c.eventSignatures[1]["图片传送完毕"] = {"", {"图片, 字节集", "图片宽度, 整数型", "图片高度, 整数型"}};
    c.eventSignatures[3]["收到一帧数据后"] = {"", {"图片, 字节集"}};
    auto method = [&](int id, const char *name, const char *alias, Id result,
                      std::initializer_list<Parameter> args, const char *help) {
        c.method(id < 4 || id == 17 ? 1 : 3, id, name, nullptr, result, args, false, help);
        c.signatures[id].english = alias;
        if (id >= 17)
            c.extensionCommands.insert(c.types.value(id == 17 ? 0 : 2) + "." + name);
    };
    method(0, "选定来源", "ChooseSource", integer,
           {{"是否用默认选择", boolean}, {"来源选项", integer, 1, -1}},
           "选择本地图像文件来源。选定返回 1，取消返回 2，失败返回 -1。来源选项为 -1 时显示文件对话框。");
    method(1, "获取图像", "GetImage", boolean, {{"是否显示用户界面", boolean}},
           "从用户选定的本地文件读取图像，按英寸裁剪和分辨率转换，成功时触发图片传送完毕。");
    method(2, "保存到文件", "SaveToFile", boolean, {{"文件名", string}},
           "在图片传送完毕事件内将本次传送的图像保存为 BMP。");
    method(3, "初始化", "Init", boolean, {}, "初始化本地图像文件来源，不访问摄像头或扫描仪。");
    method(4, "设置视频输入", "SetVideoSource", boolean, {}, "选择本地视频或图像作为静音视频来源。");
    method(5, "设置视频格式", "SetVideoFormat", boolean, {}, "设置从本地来源输出的画面宽度和高度。");
    method(6, "设置视频显示", "SetVideoDisplay", boolean, {}, "设置视频窗口中帧的显示方式。");
    method(7, "预览", "Preview", boolean, {{"预览或取消预览", boolean}, {"预览速率", integer, 1, -1}},
           "开始或停止预览已选来源。预览速率单位为毫秒，-1 使用来源帧率。");
    method(8, "视频重叠", "VideoOverlay", boolean, {{"启用或禁用", boolean}},
           "本地文件来源不支持硬件叠加。返回假并设置错误信息。");
    method(
        9, "捕获视频", "StartCapture", boolean,
        {{"是否使用默认值", boolean},
         {"文件名", string, optional},
         {"几毫秒一帧", integer, 1, 66},
         {"是否显示提示对话框", boolean, 1, 0},
         {"是否鼠标左键单击时结束", boolean, 1, 1},
         {"是否鼠标右键单击时结束", boolean, 1, 1},
         {"捕获时间", integer, 1, -1}},
        "按指定间隔从已选本地来源接收图像。文件名为空时只发送帧事件，否则同时保存无音轨 AVI。捕获时间单位为秒。");
    method(10, "设置压缩格式", "SetVideoCompression", boolean, {},
           "选择 PNG 或 JPEG 单帧格式。原版的 Windows Media Video 9 编码器在此平台不可用。");
    method(11, "保存为图片", "SaveToImage", boolean, {{"文件名", string}}, "保存当前画面为 BMP。");
    method(12, "结束捕获", "StopCapture", boolean, {}, "结束接收帧并完成 AVI 文件写入。");
    method(13, "压缩一帧图像", "Compress", binary, {{"图像", binary}},
           "需先通过设置压缩格式或指定帧压缩格式显式选择 PNG 或 JPEG。默认 WMV9 不可用。");
    method(14, "解压缩一帧图像", "UnCompress", binary, {{"图像", binary}},
           "识别 PNG 或 JPEG 压缩帧并返回 BMP 字节集。旧 WMV9 数据会报告不兼容。");
    method(15, "填充一帧图像", "FillOneFrame", boolean, {{"图像", binary}},
           "在视频窗口中显示压缩后的 PNG 或 JPEG 帧。");
    method(16, "是否可销毁", "IsCanDestroy", boolean, {}, "捕获或帧事件尚未完成时返回假。");
    method(17, "打开本地图像", "OpenLocalImage", boolean, {{"文件名", string}},
           "原生扩展。显式选定本地图像，随后可用获取图像读入。");
    method(18, "打开本地视频", "OpenLocalVideo", boolean, {{"文件名", string}},
           "原生扩展。显式选定本地 AVI、GIF 或静态图片。不会自动播放。");
    method(19, "指定帧压缩格式", "SetFrameCodec", boolean, {{"格式名", string}},
           "原生扩展。显式选择单帧编码格式 PNG 或 JPEG。");
    return c;
}
} // namespace e::catalog
