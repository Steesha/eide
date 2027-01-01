#include "../libs/catalog.hpp"

namespace e::catalog {
void addSpeechPlatform(Catalog &c) {
    c.types << "平台朗读器";
    auto reader = Id(c.types.size());
    c.nativeTypes[reader] = "e_speech_new";
    c.types << "平台识别组件";
    int component = c.types.size();
    c.nativeTypes[component] = "e_speech_component";
    c.props[component] = QStringList{"左边", "顶边", "宽度", "高度", "标记", "可视", "禁止", "鼠标指针"};
    c.propTypes[component] =
        QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型", "字节集"};
    for (auto &name : c.props[component])
        c.writableProperties[component].insert(name);
    Parameter object{"实例", reader}, mode{"操作", integer}, value{"内容", string}, path{"文件名", string};
    c.command(400, "平台朗读器状态", "e_speech_status", boolean, {object, mode});
    c.command(401, "平台朗读文本", "e_speech_say", boolean,
              {object, value, {"最长等待", integer}, {"标签编号", integer}});
    c.command(402, "平台朗读到文件", "e_speech_file", boolean, {object, value, path});
    c.command(403, "平台控制朗读", "e_speech_control", boolean, {object, mode});
    c.command(404, "平台朗读参数", "e_speech_option", boolean, {object, mode, {"取值", integer}});
    c.command(405, "平台本地声音列表", "e_speech_list", string, {object});
    c.signatures[405].result += "[]";
    c.signatures[405].abi->flags |= 64;
    c.command(406, "平台选择朗读声音", "e_speech_voice", boolean, {object, {"名称", string}});
    c.command(407, "平台提取文档文本", "e_speech_text", string, {path, {"解析XML", boolean}});
}
} // namespace e::catalog
