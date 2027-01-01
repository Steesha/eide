#include "workbench.hpp"

namespace e::ide {
namespace {
QDialogButtonBox *classButtons(QDialog &d) {
    auto buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText("确定");
    buttons->button(QDialogButtonBox::Cancel)->setText("取消");
    QObject::connect(buttons, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    return buttons;
}
} // namespace

void Workbench::newClass() {
    sync();
    refreshIndex();
    QSet<Str> used;
    QMap<Str, Str> bases;
    for (const auto &s : symbols.classDeclarations()) {
        if (s.category == "子程序")
            continue;
        auto key = s.name.toCaseFolded();
        used << key;
        if (s.category == "类" && !s.isFinal())
            bases.insert(key, s.name);
    }
    QDialog d(this);
    d.setObjectName("insertClassDialog");
    d.setWindowTitle("插入类");
    d.setMinimumWidth(365);
    auto layout = new QFormLayout(&d);
    auto name = new QLineEdit;
    name->setObjectName("className");
    auto base = new QComboBox;
    base->setObjectName("baseClass");
    base->addItem("（无）", Str{});
    for (const auto &value : bases)
        base->addItem(value, value);
    if (auto e = editor())
        base->setCurrentIndex(qMax(0, base->findData(bases.value(e->currentUnit().toCaseFolded()))));
    auto visible = new QCheckBox("公开");
    visible->setObjectName("publicClass");
    auto sealed = new QCheckBox("终结（禁止继续派生）");
    sealed->setObjectName("finalClass");
    auto life = new QCheckBox("生成构造和析构方法");
    life->setObjectName("classLifetime");
    auto buttons = classButtons(d);
    auto tip = new QLabel;
    layout->addRow("类名", name);
    layout->addRow("基类", base);
    layout->addRow("属性", visible);
    layout->addRow("", sealed);
    layout->addRow("", life);
    layout->addRow(tip);
    layout->addRow(buttons);
    auto validate = [&] {
        auto value = name->text().trimmed();
        auto token = Lexer(value).next();
        Str warning;
        if (value.isEmpty() || token.kind != TokenKind::Identifier || token.raw != value)
            warning = "请输入有效的类名";
        else if (basicId(value) != ~Id(0) || value == "字体" || used.contains(value.toCaseFolded()))
            warning = "类名与现有的类型或程序集重名";
        tip->setText(warning);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(warning.isEmpty());
    };
    connect(name, &QLineEdit::textChanged, &d, validate);
    validate();
    if (d.exec() != QDialog::Accepted)
        return;
    auto id = name->text().trimmed();
    QStringList attrs;
    if (visible->isChecked())
        attrs << "公开";
    if (sealed->isChecked())
        attrs << "终结";
    auto src = project.uniquePath("源码", id, ".ecc");
    auto text =
        ".版本 2\n" + declaration("类", {id, base->currentData().toString(), attrs.join(' ')}) + "\n";
    if (life->isChecked())
        text += "\n.构造\n\n.析构\n\n";
    project.add("源码", src, text.toUtf8());
    dirty();
    refreshIndex();
    activate(src);
    if (auto e = editor())
        e->go(2);
}

void Workbench::overrideMethod() {
    codeView();
    auto page = editor();
    if (!page)
        return;
    sync();
    refreshIndex();
    auto unit = page->currentUnit();
    QMap<Str, Symbol> classes;
    QMap<Str, QVector<Symbol>> methods;
    for (const auto &s : symbols.classDeclarations()) {
        if (s.category == "类")
            classes[s.name.toCaseFolded()] = s;
        else if (s.category == "子程序")
            methods[s.owner.toCaseFolded()] << s;
    }
    auto id = unit.toCaseFolded();
    require(classes.contains(id) && classes[id].file == currentFile(), "请先将光标移到派生类中");
    auto base = classes[id].type;
    require(!base.isEmpty(), "当前类没有基类。请在类声明的基类栏中选择要继承的类。");
    QSet<Str> visited{id}, implemented{"_初始化", "_销毁"};
    for (const auto &s : methods.value(id))
        implemented << s.name.toCaseFolded();
    QVector<Symbol> candidates;
    while (!base.isEmpty()) {
        auto key = base.toCaseFolded();
        require(!visited.contains(key), "类循环继承 " + base);
        visited << key;
        require(classes.contains(key), "找不到基类 " + base + "，请检查工程模块和条件编译分支");
        require(!classes[key].isFinal(), "不能继承终结类 " + base);
        for (const auto &s : methods.value(key)) {
            auto signature = s.name.toCaseFolded();
            if (implemented.contains(signature))
                continue;
            implemented << signature;
            if (!s.isFinal())
                candidates << s;
        }
        base = classes[key].type;
    }
    if (candidates.isEmpty()) {
        QMessageBox::information(this, "重写基类方法",
                                 "没有可重写的方法。已实现的方法、终结方法及构造和析构会自动略过。");
        return;
    }
    QDialog d(this);
    d.setObjectName("overrideMethodDialog");
    d.setWindowTitle("重写基类方法");
    d.resize(535, 330);
    auto layout = new QVBoxLayout(&d);
    layout->addWidget(new QLabel("在 " + unit + " 中重写"));
    auto list = new QListWidget;
    list->setObjectName("inheritedMethods");
    for (const auto &s : candidates) {
        auto item = new QListWidgetItem(art().completion(s),
                                        s.owner + "." + s.name + " (" + s.args.join(", ") + ")" +
                                            (s.type.isEmpty() ? "" : "  →  " + s.type),
                                        list);
        item->setToolTip(s.description());
    }
    layout->addWidget(list);
    auto hintLabel = new QLabel;
    hintLabel->setWordWrap(true);
    layout->addWidget(hintLabel);
    connect(list, &QListWidget::currentRowChanged, &d, [&](int row) {
        auto s = candidates.value(row);
        hintLabel->setText((s.visible ? Str("公开 ") : Str{}) + "重写    " + s.help);
    });
    list->setCurrentRow(0);
    connect(list, &QListWidget::itemDoubleClicked, &d, &QDialog::accept);
    layout->addWidget(classButtons(d));
    if (d.exec() != QDialog::Accepted || list->currentRow() < 0)
        return;
    const auto &s = candidates.at(list->currentRow());
    page->selectMethod(s.name, {s.type, s.paramDeclarations}, unit, s.visible ? "公开 重写" : "重写");
    sync(false);
    refreshIndex();
}
} // namespace e::ide
