#include "workbench.hpp"

namespace e::ide {
namespace {
QStringList distinct(const Str &text) {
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
} // namespace
QStringList EditorSettings::defaultPhrases() {
    auto root = libraryPath();
    if (!root.isEmpty()) {
        QFile name(root + "/../name.txt");
        if (name.open(QIODevice::ReadOnly) && name.size() < 1024 * 1024) {
            auto b = name.readAll();
            try {
                auto text = b.startsWith("\xef\xbb\xbf") ? utf8(b) : gb(b);
                auto values = distinct(text);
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

void Workbench::editorSettings() {
    auto prefs = symbols.settings;
    QDialog dialog(this);
    dialog.setObjectName("editorSettings");
    dialog.setWindowTitle("系统配置对话框");
    auto box = new QVBoxLayout(&dialog);
    auto tabs = new QTabWidget;
    box->addWidget(tabs);
    auto input = new QWidget, view = new QWidget;
    tabs->addTab(input, "编辑");
    tabs->addTab(view, "显示");
    auto layout = new QGridLayout(input);
    auto group = new QGroupBox("默认输入法");
    auto modes = new QVBoxLayout(group);
    auto keys = new QButtonGroup(group);
    for (auto name : {"首拼及全拼", "双拼", "英文"}) {
        auto button = new QRadioButton(name);
        keys->addButton(button, keys->buttons().size());
        modes->addWidget(button);
    }
    layout->addWidget(group, 0, 0);
    auto words = new QPushButton("编辑名称输入词组(&E)");
    layout->addWidget(words, 0, 1);
    auto southern = new QCheckBox("拼音类输入法支持南方音");
    auto automatic = new QCheckBox("即时输入提示");
    auto syntax = new QCheckBox("输入新语句行后自动检查并提示语法错误");
    auto historyCount = new QSpinBox;
    historyCount->setRange(0, 100);
    layout->addWidget(southern, 1, 0, 1, 2);
    layout->addWidget(automatic, 2, 0, 1, 2);
    layout->addWidget(syntax, 3, 0, 1, 2);
    layout->addWidget(new QLabel("剪辑历史记录数"), 4, 0);
    layout->addWidget(historyCount, 4, 1);
    auto profile = new QComboBox;
    profile->setObjectName("shortcutProfile");
    profile->addItems({"易语言原版（默认）", "原有 IDE 键位"});
    layout->addWidget(new QLabel("快捷键方案"), 5, 0);
    layout->addWidget(profile, 5, 1);
    auto summary = new QLabel;
    layout->addWidget(summary, 6, 0, 1, 2);
    auto describe = [=] {
        summary->setText(profile->currentIndex() == 0 ? "F7 编译，F8 单步跟踪，Ctrl+F7 书签跳转。"
                                                      : "F7 查看代码，F8 编译，Ctrl+F7 检查程序。");
    };
    connect(profile, qOverload<int>(&QComboBox::currentIndexChanged), &dialog, describe);
    layout->setRowStretch(7, 1);
    auto visual = new QFormLayout(view);
    auto flow = new QCheckBox("画程序分支流程线");
    auto tree = new QCheckBox("画参数归属线");
    auto names = new QCheckBox("显示参数名称");
    auto numbers = new QCheckBox("显示行号");
    for (auto option : {flow, tree, names, numbers})
        visual->addRow(option);
    auto gap = new QSpinBox;
    gap->setRange(0, 24);
    visual->addRow("语句行间距", gap);
    auto load = [&] {
        keys->button(int(prefs.mode))->setChecked(true);
        profile->setCurrentIndex(prefs.classicShortcuts ? 0 : 1);
        describe();
        southern->setChecked(prefs.southern);
        automatic->setChecked(prefs.automatic);
        syntax->setChecked(prefs.syntax);
        historyCount->setValue(prefs.clipboardLimit);
        gap->setValue(prefs.lineGap);
        flow->setChecked(prefs.flowLines);
        tree->setChecked(prefs.argumentLines);
        names->setChecked(prefs.argumentNames);
        numbers->setChecked(prefs.lineNumbers);
    };
    load();
    connect(words, &QPushButton::clicked, &dialog, [&] {
        QDialog window(&dialog);
        window.setWindowTitle("名称词组编辑对话框");
        auto column = new QVBoxLayout(&window);
        auto field = new QPlainTextEdit(prefs.phrases.join('\n'));
        column->addWidget(field);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        auto clean = buttons->addButton("自动整理(&A)", QDialogButtonBox::ActionRole);
        buttons->button(QDialogButtonBox::Ok)->setText("确认(&O)");
        buttons->button(QDialogButtonBox::Cancel)->setText("取消(&C)");
        connect(clean, &QPushButton::clicked, &window, [&] {
            auto list = distinct(field->toPlainText());
            list.sort(Qt::CaseInsensitive);
            field->setPlainText(list.join('\n'));
        });
        connect(buttons, &QDialogButtonBox::accepted, &window, &QDialog::accept);
        connect(buttons, &QDialogButtonBox::rejected, &window, &QDialog::reject);
        column->addWidget(buttons);
        window.resize(350, 390);
        if (window.exec() == QDialog::Accepted)
            prefs.phrases = distinct(field->toPlainText());
    });
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    auto reset = buttons->addButton("置回默认值(&D)", QDialogButtonBox::ResetRole);
    buttons->button(QDialogButtonBox::Ok)->setText("确认(&O)");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消(&C)");
    connect(reset, &QPushButton::clicked, &dialog, [&] {
        prefs = EditorSettings{};
        prefs.phrases = EditorSettings::defaultPhrases();
        load();
    });
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    box->addWidget(buttons);
    dialog.resize(408, 398);
    if (dialog.exec() != QDialog::Accepted)
        return;
    prefs.mode = EditorSettings::Input(keys->checkedId());
    prefs.classicShortcuts = profile->currentIndex() == 0;
    prefs.southern = southern->isChecked();
    prefs.automatic = automatic->isChecked();
    prefs.syntax = syntax->isChecked();
    prefs.lineNumbers = numbers->isChecked();
    prefs.flowLines = flow->isChecked();
    prefs.argumentNames = names->isChecked();
    prefs.argumentLines = tree->isChecked();
    prefs.lineGap = gap->value();
    prefs.clipboardLimit = historyCount->value();
    prefs.save();
    symbols.settings = prefs;
    applyShortcuts();
    while (clips->count() > prefs.clipboardLimit)
        delete clips->takeItem(clips->count() - 1);
    for (auto e : editors)
        e->refreshColors();
    refreshLibraryPages();
}
} // namespace e::ide
