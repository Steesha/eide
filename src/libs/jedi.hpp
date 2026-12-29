#pragma once
#include "vclbase.hpp"

namespace e::vcl {
// The Delphi SDK uses a separate ordinal space for each library. Empty
// entries in the font selector precede the selected name and index.
inline const QVector<Definition> &jediDefinitions() {
    static const QVector<Definition> entries={
        {},
        {"鼠标手势框",{
            {"接收组合手势",Flag,1},{"检测单位",Number,15},{"正在检测",Flag},{"底色",Number,-16777201},
            {"边框"}},
            {"组合手势","上","下","左","右","左上","左下","右上","右下"}},
        {"文件名编辑框",{
            {"允许拖放",Flag,1},{"添加引号",Flag,1},{"自动选择设置",Hidden},{"自动选择文件",Flag,1},
            {"自动选择目录",Flag},{"自动选择网页浏览历史",Flag},{"自动选择网页浏览近期",Flag},{"自动完成设置",Hidden},
            {"自动提示",Flag,1},{"自动附加",Flag},{"自动添加搜索",Flag},{"自动过滤前缀",Flag},
            {"方向键显示下拉框",Flag},{"平面按钮",Flag},{"按钮宽度",Number,21},{"默认后缀",String},
            {"所有文件",String},{"对话框类型"},{"对话框设置",Hidden},{"只读方式打开",Flag},
            {"覆盖提示",Flag,1},{"隐藏只读复选框",Flag},{"不改变目录",Flag},{"显示帮助按钮",Flag},
            {"取消检查无效字符",Flag},{"允许多选",Flag},{"扩展标记",Flag},{"路径必须存在",Flag,1},
            {"文件必须存在",Flag,1},{"询问创建",Flag},{"忽略共享错误",Flag},{"只读提示",Flag},
            {"不可创建文件",Flag},{"不显示网络按钮",Flag},{"显示短文件名",Flag},{"老式对话框",Flag},
            {"取快捷方式文件",Flag},{"可调整尺寸",Flag},{"不添加到近期打开列表",Flag},{"显示隐藏文件",Flag},
            {"对话框标题",String},{"直接输入",Flag,1},{"禁止状态背景颜色",Number,-16777201},{"禁止状态文本颜色",Number,-16777200},
            {"掩码",String},{"文件名",String},{"过滤器",String},{"过滤器索引",Number,1},
            {"单线边框",Flag},{"图片",Data},{"图片类型"},{"初始目录",String},
            {"分割图片",Number,1},{"只读",Flag},{"显示按钮",Flag,1},{"内容",String},
            {"长文件名",String},{"短文件名",String},{"底色",Number,-16777211},{"字体",Font},
            {"边框类型",Number,1}},
            {"显示对话框后","显示对话框前","按钮被单击","拖拽文件","内容被改变"}},
        {"目录编辑框",{
            {"允许拖放",Flag,1},{"提示文本",String},{"自动选择设置",Hidden},{"自动选择文件",Flag,1},
            {"自动选择目录",Flag,1},{"自动选择网页浏览历史",Flag},{"自动选择网页浏览近期",Flag},{"自动完成设置",Hidden},
            {"自动提示",Flag,1},{"自动附加",Flag},{"自动添加搜索",Flag},{"自动过滤器前缀",Flag},
            {"方向键显示下拉框",Flag},{"平面按钮",Flag},{"按钮宽度",Number,21},{"对话框类型",Number,1},
            {"显示新建文件夹按钮",Flag,1},{"直接输入",Flag,1},{"禁止状态背景颜色",Number,-16777201},{"禁止状态文本颜色",Number,-16777200},
            {"掩码",String},{"单线边框",Flag},{"图片",Data},{"图片类型"},
            {"初始目录",String},{"分割图片",Number,1},{"只读",Flag},{"显示按钮",Flag,1},
            {"内容",String},{"长文件名",String},{"短文件名",String},{"底色",Number,-16777211},
            {"字体",Font},{"边框类型",Number,1}},
            {"显示对话框后","显示对话框前","按钮被单击","拖拽文件","内容被改变"}},
        {"每日一贴",{
            {"提示标题",String},{"提示标题字体",Font},{"提示标题颜色",Number,-16777208},{"提示内容",String},
            {"提示内容字体",Font},{"提示内容颜色",Number,-16777208},{"窗口标题",String},{"在启动时显示",Flag,1},
            {"提示框标题",String},{"隐藏提示框",Flag},{"样式"},{"底色",Number,-16777201},
            {"关闭按钮标题",String},{"禁用关闭按钮",Flag},{"显示关闭按钮",Flag,1},{"下一帖按钮标题",String},
            {"禁用下一帖按钮",Flag},{"显示下一帖按钮",Flag,1}},
            {"启动前","关闭后"}},
        {"字体选择框",{
            {"背景颜色",Number,-16777211},{"字体颜色",Number,-16777208},{"字体",Font},{"选项",Hidden},
            {"字体预览",Flag},{"只列出Ansi字体",Flag},{"只列出全真字体",Flag},{"只列出定宽字体",Flag},
            {"只列出非OEM字体",Flag},{"只列出OEM字体",Flag},{""},{""},
            {""},{""},{"被选字体名称",String},{"被选字体索引",Number,-1},
            {"高亮背景颜色",Number,-16777203},{"高亮字体颜色",Number,-16777202}},
            {"字体被选择"}},
        {"带按钮编辑框",{
            {"文本位置"},{"总是启用按钮",Flag},{"自动完成项",String},{"自动完成设置",Hidden},
            {"自动提示",Flag,1},{"自动附加",Flag},{"自动添加搜索",Flag},{"自动过滤器前缀",Flag},
            {"方向键显示下拉框",Flag},{"边框类型",Number,1},{"平面按钮",Flag},{"按钮宽度",Number,21},
            {"直接输入",Flag,1},{"禁止状态背景颜色",Number,-16777201},{"禁止状态文本颜色",Number,-16777200},{"掩码",String},
            {"单线边框",Flag},{"图片",Data},{"图片类型"},{"分割图片",Number,1},
            {"显示按钮",Flag,1},{"内容",String},{"底色",Number,-16777211},{"字体",Font},
            {"只读",Flag}},
            {"按钮被单击"}},
    };
    return entries;
}
} // namespace e::vcl

#ifdef QT_WIDGETS_LIB
namespace e::rt {
QWidget *makeJedi(const QString &kind,const QJsonObject &settings,QWidget *parent);
bool bindJedi(QObject *object,const QString &event,EventHandler handler);
std::optional<QString> readJedi(QObject *object,const QString &key);
bool writeJedi(QObject *object,const QString &key,const QString &value);
std::optional<QByteArray> jediBytes(QObject *object,const QString &key);
bool writeJediBytes(QObject *object,const QString &key,const QByteArray &value);
std::optional<QVariant> jediCommand(QObject *object,int op,const QVariantList &args);
} // namespace e::rt
#endif
