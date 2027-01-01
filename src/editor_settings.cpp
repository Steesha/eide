#include "completion.hpp"
#include <QFile>
#include <QSettings>

namespace e::ide {
QStringList EditorSettings::parsePhrases(const Str &text) {
    QStringList words;
    QSet<Str> seen;
    for (auto word : text.split('\n')) {
        word = word.trimmed();
        if (word.isEmpty() || word.size() > 128 || seen.contains(word.toCaseFolded()))
            continue;
        seen.insert(word.toCaseFolded());
        words << word;
        if (words.size() == 8192)
            break;
    }
    return words;
}
QStringList EditorSettings::defaultPhrases() {
    auto root = libraryPath();
    if (!root.isEmpty()) {
        QFile name(root + "/../name.txt");
        if (name.open(QIODevice::ReadOnly) && name.size() < 1024 * 1024) {
            auto b = name.readAll();
            try {
                auto text = b.startsWith("\xef\xbb\xbf") ? utf8(b) : gb(b);
                auto values = parsePhrases(text);
                if (!values.isEmpty())
                    return values;
            } catch (const Error &) {
            }
        }
    }
    return Str("易语言 程序 程序集 子程序 参数 变量 局部变量 全局变量 成员 数据类型 常量 资源 图片 声音 文本 整数 数值 窗口 标题 地址 文件名 路径 名称 内容 位置 次数 返回值 时间 结果 索引")
        .split(' ');
}
EditorSettings EditorSettings::load() {
    QSettings config("ECC", "EasyIDE");
    config.beginGroup("Editor");
    EditorSettings p;
    p.classicShortcuts = config.value("classicShortcuts", true).toBool();
    p.mode = Input(qBound(0, config.value("keyboard", 0).toInt(), 2));
    p.southern = config.value("southern", true).toBool();
    p.automatic = config.value("automatic", true).toBool();
    p.syntax = config.value("syntax", true).toBool();
    p.lineNumbers = config.value("lineNumbers", true).toBool();
    p.flowLines = config.value("flowLines", true).toBool();
    p.argumentLines = config.value("argumentLines", true).toBool();
    p.argumentNames = config.value("argumentNames", true).toBool();
    p.lineGap = qBound(0, config.value("lineGap", 4).toInt(), 24);
    p.clipboardLimit = qBound(0, config.value("clipboardLimit", 6).toInt(), 100);
    p.phrases = config.contains("phrases") ? config.value("phrases").toStringList() : defaultPhrases();
    return p;
}
void EditorSettings::save() const {
    QSettings config("ECC", "EasyIDE");
    config.beginGroup("Editor");
    config.setValue("keyboard", int(mode));
    config.setValue("classicShortcuts", classicShortcuts);
    config.setValue("southern", southern);
    config.setValue("automatic", automatic);
    config.setValue("syntax", syntax);
    config.setValue("lineNumbers", lineNumbers);
    config.setValue("flowLines", flowLines);
    config.setValue("argumentLines", argumentLines);
    config.setValue("argumentNames", argumentNames);
    config.setValue("lineGap", lineGap);
    config.setValue("clipboardLimit", clipboardLimit);
    config.setValue("phrases", phrases);
}

} // namespace e::ide
