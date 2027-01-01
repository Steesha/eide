#include "../libs/catalog.hpp"

namespace e::catalog {
void addGeometry(Catalog &c);
void addProcessorPlatform(Catalog &c);
void addEnvironmentPlatform(Catalog &c);
void addDesktopPlatform(Catalog &c);
void addXmlrpcPlatform(Catalog &c);
void addGraphicsPlatform(Catalog &c);
void addSurfacesPlatform(Catalog &c);
void addDropPlatform(Catalog &c);
void addPlaybackPlatform(Catalog &c);
void addOfficePlatform(Catalog &c);
void addScenePlatform(Catalog &c);
void addSpeechPlatform(Catalog &c);
void addMailPlatform(Catalog &c);
void addDownloadPlatform(Catalog &c);
void addTransportPlatform(Catalog &c);
void addWizardPlatform(Catalog &c);
void addWebformPlatform(Catalog &c);
void addInternetPlatform(Catalog &c);
void addRequestPlatform(Catalog &c);
void addTorrentPlatform(Catalog &c);
void addJavaPlatform(Catalog &c);
void addPhonePlatform(Catalog &c);
void addWnetPlatform(Catalog &c);
void addUiPlatform(Catalog &c);
void addMidiPlatform(Catalog &c);
void addMixerPlatform(Catalog &c);
void addRecordingPlatform(Catalog &c);
void addRegexPlatform(Catalog &c);
void addTaskbarPlatform(Catalog &c);
void addInterfacePlatform(Catalog &c);
Library platformLibrary() {
    Catalog c("ePlatform", "A2476A081CB741D89575F86A0FB77B7B", "跨平台系统接口", 1, 0, 2857);
    c.command(0, "系统转换字形", "e_os_script", string, {{"文本", string}, {"转为繁体", boolean}},
              "按当前系统的中文转换规则简繁互转。");
    c.command(1, "系统编码文本", "e_os_encode", binary, {{"文本", string}, {"编码", string}},
              "按给定字符编码返回字节，不添加结束符。例如 UTF-8、Big5、Shift-JIS。");
    c.command(2, "系统解码文本", "e_os_decode", string, {{"数据", binary}, {"编码", string}},
              "按给定字符编码将字节集转换为文本。");
    c.command(3, "系统创建编码转换", "e_transcode_open", integer,
              {{"源编码", string}, {"目标编码", string}});
    c.command(4, "系统转换字节编码", "e_transcode_run", binary,
              {{"句柄", integer}, {"数据", binary}, {"成功", boolean, optional | ref}});
    c.command(5, "系统关闭编码转换", "e_transcode_close", boolean, {{"句柄", integer}});
    c.command(2803, "系统取版本号", "e_os_version_part", integer, {{"分量", integer}},
              "读取运行平台的版本。1 为主版本，2 为次版本，3 为补丁或 Windows 内部版本。未知分量返回 -1。");
    c.command(2808, "系统取随机整数", "e_os_rand", integer, {{"下限", integer}, {"上限", integer}},
              "使用操作系统的随机源，包含两端。与置随机数种子控制的序列相互独立。");
    c.command(2809, "系统取UTC时间", "e_utc_now", date, {{"毫秒", integer, ref | optional}},
              "读取当前 UTC 日期和时间，精确到秒。毫秒参数返回同一次读取的小数部分。");
    addProcessorPlatform(c);
    addEnvironmentPlatform(c);
    addDesktopPlatform(c);
    addGeometry(c);
    addXmlrpcPlatform(c);
    addGraphicsPlatform(c);
    addSurfacesPlatform(c);
    addDropPlatform(c);
    addPlaybackPlatform(c);
    addOfficePlatform(c);
    addScenePlatform(c);
    for (auto name : {"平台纹理", "平台基础纹理", "平台立体纹理", "平台立方体纹理"})
        c.objectFamilies.insert(name, "纹理");
    addSpeechPlatform(c);
    addMailPlatform(c);
    addDownloadPlatform(c);
    addTransportPlatform(c);
    addWizardPlatform(c);
    addWebformPlatform(c);
    addInternetPlatform(c);
    addTorrentPlatform(c);
    addJavaPlatform(c);
    addPhonePlatform(c);
    addWnetPlatform(c);
    addUiPlatform(c);
    addMidiPlatform(c);
    addMixerPlatform(c);
    addZipPlatform(c);
    addRecordingPlatform(c);
    addRegexPlatform(c);
    addXmlPlatform(c);
    addStructuresPlatform(c);
    addCalculationPlatform(c);
    addConsolePlatform(c);
    addBitmapPlatform(c);
    addCommobjPlatform(c);
    addSqlitePlatform(c);
    addEdbPlatform(c);
    addIpcPlatform(c);
    addThreadsPlatform(c);
    addMysqlPlatform(c);
    addCalendarPlatform(c);
    addImageGroupPlatform(c);
    addFigurePlatform(c);
    addVectorFramePlatform(c);
    addOaPlatform(c);
    // Append new native types so existing ePlatform type numbers stay stable.
    addImageConvertPlatform(c);
    addRequestPlatform(c);
    addTaskbarPlatform(c);
    addInterfacePlatform(c);
    c.command(2790, "平台压缩ZLIB", "e_zlib_compress", binary, {{"原始数据", binary}});
    c.command(2791, "平台解压ZLIB", "e_zlib_uncompress", binary,
              {{"压缩数据", binary}, {"原始长度", integer}});
    c.command(2792, "平台取数据摘要", "e_md5", string, {{"字节集数据", binary}});
    c.command(2793, "平台压缩GZIP", "e_gzip_compress", binary, {{"数据", binary}},
              "将字节集写成标准 GZIP 数据。空输入也生成完整数据流。");
    c.command(2794, "平台解压GZIP", "e_gzip_uncompress", binary, {{"数据", binary}},
              "逐段校验并合并 GZIP 数据，累计输出上限为 512 MiB。损坏或越界返回空字节集。");
    c.command(2800, "平台等待并处理事件", "e_spec_delay", 0, {{"等待时间", integer}});
    c.command(2801, "平台置文本替换符", "e_spec_set", boolean,
              {{"半角", string}, {"左引号", string}, {"右引号", string}, {"前缀", string}});
    c.command(
        2802, "平台取文本替换符", "e_spec_get", 0,
        {{"半角", string, ref}, {"左引号", string, ref}, {"右引号", string, ref}, {"前缀", string, ref}});
    return c;
}
} // namespace e::catalog
