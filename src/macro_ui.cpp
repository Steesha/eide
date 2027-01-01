#include "workbench.hpp"

namespace e::ide {
void Workbench::macroSettings() {
    sync();
    QDialog dialog(this);
    dialog.setWindowTitle("工程宏定义和预处理预览");
    dialog.setObjectName("macroSettingsDialog");
    dialog.resize(815, 535);
    auto layout = new QGridLayout(&dialog);
    auto platform = new QComboBox;
    platform->setObjectName("macroPlatform");
    platform->addItem("本机  " + MacroTarget::host().name(), "host");
    platform->addItem("Windows-x86", "win32");
    platform->addItem("原格式  Windows x86（.e / .ec）", "legacy");
    for (auto &system : allPlatforms())
        for (const Str &cpu : QStringList{"x64", "arm64"}) {
            auto name = system + "-" + cpu;
            platform->addItem(name, name);
        }
    platform->addItem("Linux-x86", "linux-x86");
    for (int i = 0; i < platform->count(); ++i) {
        if (MacroTarget::parse(platform->itemData(i).toString()).name() != buildTarget.name())
            continue;
        platform->setCurrentIndex(i);
        break;
    }
    auto sourceFiles = new QComboBox;
    sourceFiles->addItems(project.editableSources());
    sourceFiles->setCurrentText(currentFile());
    auto definitions = new QPlainTextEdit;
    definitions->setObjectName("macroDefinitions");
    definitions->setLineWrapMode(QPlainTextEdit::NoWrap);
    definitions->setPlaceholderText("每行一个宏名或 宏名=值");
    auto original = project.index.value("宏定义");
    require(original.isUndefined() || original.isObject(), "工程宏定义应按名称和值分列");
    const auto old = original.toObject();
    QStringList lines;
    for (auto it = old.begin(); it != old.end(); ++it)
        lines << it.key() + "=" + macroValueText(it.value());
    definitions->setPlainText(lines.join('\n'));
    auto predefined = new QListWidget;
    predefined->setObjectName("macroBuiltins");
    auto preview = new QPlainTextEdit;
    preview->setObjectName("macroPreview");
    preview->setReadOnly(true);
    preview->setFont(sourceFont());
    preview->setLineWrapMode(QPlainTextEdit::NoWrap);
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    layout->addWidget(platform, 0, 0);
    layout->addWidget(sourceFiles, 0, 1);
    layout->addWidget(new QLabel("工程宏定义（写入 .eproj）"), 1, 0);
    layout->addWidget(new QLabel("当前源码展开结果"), 1, 1);
    layout->addWidget(definitions, 2, 0);
    layout->addWidget(new QLabel("目标内置宏（只读）"), 3, 0);
    layout->addWidget(predefined, 4, 0);
    layout->addWidget(preview, 2, 1, 3, 1);
    layout->addWidget(new QLabel("选择目标只影响预览。编译使用本机架构，导出原格式固定使用 Windows x86。"),
                      5, 0, 1, 2);
    layout->addWidget(buttons, 6, 0, 1, 2);
    layout->setColumnStretch(0, 1);
    layout->setColumnStretch(1, 2);
    layout->setRowStretch(2, 1);
    layout->setRowStretch(4, 2);
    auto values = [&] {
        if (!definitions->document()->isModified())
            return old;
        Json result;
        for (auto line : definitions->toPlainText().split('\n')) {
            if (line.trimmed().isEmpty())
                continue;
            auto name = line.section('=', 0, 0).trimmed();
            require(!result.contains(name), "重复的宏名 " + name);
            defineMacro(result, line);
            // Preserve the JSON type when a different row was edited.
            const auto previous = old.value(name);
            if ((previous.isDouble() || previous.isBool()) &&
                macroValueText(previous) == result.value(name).toString())
                result[name] = previous;
        }
        return result;
    };
    auto update = [&] {
        auto target = MacroTarget::parse(platform->currentData().toString());
        auto macros = target.builtins();
        predefined->clear();
        for (auto it = macros.cbegin(); it != macros.cend(); ++it)
            predefined->addItem(it.key() + "=" + it.value());
        try {
            auto name = sourceFiles->currentText();
            auto text = utf8(project.files.value(name));
            auto defined = values();
            preview->setPlainText(defined.isEmpty() && !hasDirectives(text)
                                      ? text
                                      : expandSource(text, name, defined, target, true).text);
        } catch (const Error &e) {
            preview->setPlainText(e.message);
        }
    };
    connect(platform, &QComboBox::currentTextChanged, &dialog, update);
    connect(sourceFiles, &QComboBox::currentTextChanged, &dialog, update);
    connect(definitions, &QPlainTextEdit::textChanged, &dialog, update);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, [&] {
        try {
            auto macros = values();
            if (macros != old) {
                if (macros.isEmpty())
                    project.index.remove("宏定义");
                else
                    project.index["宏定义"] = macros;
                dirty();
                fillLibrary();
                refreshIndex();
                for (auto e : editors)
                    e->refreshColors();
            }
            dialog.accept();
        } catch (const Error &e) {
            QMessageBox::warning(&dialog, "宏定义", e.message);
        }
    });
    update();
    dialog.exec();
}
} // namespace e::ide
