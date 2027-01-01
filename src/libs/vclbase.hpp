#pragma once
#include <QtCore>

namespace e::vcl {
enum Type { Number, Flag, String, Data, Font, Hidden };
struct Field {
    const char *name;
    Type type = Number;
    int initial = 0;
};
struct Definition {
    const char *name = "";
    QVector<Field> fields;
    QStringList events;
};
// Component and field ordinals are part of the .e format. The runtime and
// catalog share these lists so a property can never drift to a different slot.
inline const QVector<Definition> &definitions() {
    static const QVector<Definition> entries = {
        {},
        {},
        {"VCL窗体", {{"底色", Number, -16777216}}, {}},
        {"VCL面板", {{"边框"}, {"底色", Number, -16777216}, {"底图", Data}, {"底图方式"}, {"对齐"}}, {}},
        {"VCL表格",
         {{"有边框", Flag, 1},
          {"列数", Number, 5},
          {"行数", Number, 5},
          {"当前列", Number, 1},
          {"当前行", Number, 1},
          {"默认列宽度", Number, 64},
          {"默认行高度", Number, 24},
          {"当前单元格可否编辑", Flag},
          {"固定行列颜色", Number, -16777216},
          {"固定列数", Number, 1},
          {"固定行数", Number, 1},
          {"表格高度"},
          {"表格宽度"},
          {"表格线宽度", Number, 1},
          {"首可见列", Number, 1},
          {"首可见行", Number, 1},
          {"可见列数"},
          {"可见行数"},
          {"滚动条", Number, 3},
          {"显示固定列表格线", Flag, 1},
          {"显示固定行表格线", Flag, 1},
          {"显示纵向表格线", Flag, 1},
          {"显示横向表格线", Flag, 1},
          {"区域选择", Flag, 1},
          {"高亮选中", Flag, 1},
          {"可调整行高", Flag},
          {"可调整列宽", Flag},
          {"可调整行位置", Flag},
          {"可调整列位置", Flag},
          {"允许编辑", Flag},
          {"Tab键移动焦点", Flag},
          {"整行选择", Flag},
          {"总是显示编辑框", Flag},
          {"滚动条跟踪", Flag}},
         {"列被移动", "行被移动", "单元格被选择"}},
        {"VCL高级组合框",
         {{"类型"},
          {"下拉列表项目数", Number, 8},
          {"图片组", Data},
          {"内容", String},
          {"自动补全", Flag, 1},
          {"显示建议", Flag},
          {"自动添加", Flag},
          {"建议搜索", Flag},
          {"过滤前缀", Flag},
          {"使用Tab键", Flag},
          {"上下箭头键显示建议", Flag},
          {"已下拉", Hidden},
          {"现行选中项", Number, -1},
          {"编辑框最大允许长度"},
          {"编辑框起始选择位置"},
          {"编辑框被选择字符数"}},
         {"开始编辑", "结束编辑", "列表项被选择", "编辑内容被改变", "将弹出列表"}},
        {"选择颜色对话框", {{"颜色"}}, {}},
        {"寻找文本对话框",
         {{"寻找文本", String},
          {"向下查找", Flag, 1},
          {"全字匹配", Flag},
          {"区分大小写", Flag},
          {"禁止查找方向", Flag},
          {"禁止全字匹配", Flag},
          {"禁止区分大小写", Flag},
          {"隐藏查找方向", Flag},
          {"隐藏全字匹配", Flag},
          {"隐藏区分大小写", Flag},
          {"继续查找", Flag}},
         {"查找下一个", "被显示", "被关闭"}},
        {"带标签编辑框",
         {{"边框", Number, 1},
          {"内容", String},
          {"文本颜色", Number, -16777216},
          {"背景颜色", Number, -16777216},
          {"字体", Font},
          {"标题位置"},
          {"标题", Hidden},
          {"标题内容", String},
          {"标题文本颜色", Number, -16777216},
          {"标题背景颜色", Number, -16777216},
          {"标题字体", Font},
          {"标题提示文本", String},
          {"是否启用标题提示", Flag},
          {"只读", Flag},
          {"最大长度"},
          {"提示文本", String},
          {"是否启用提示", Flag},
          {"英文大小写"}},
         {"内容被修改", "编辑框被双击", "标签被单击", "标签被双击"}},
        {"掩码编辑框",
         {{"掩码", String},
          {"底色", Number, -16777211},
          {"边缘倾斜", Hidden},
          {"左边", Flag},
          {"顶边", Flag},
          {"右边", Flag},
          {"底边", Flag},
          {"边框", Number, 1},
          {"英文大小写"},
          {"只读", Flag},
          {"内容", String},
          {"字体", Font},
          {"文本颜色", Number, -16777208}},
         {"数据被录入", "数据被修改", "数据格式错误"}},
        {"位图按钮",
         {{"图片", Data},
          {"类型"},
          {"图片位置"},
          {"边距", Number, -1},
          {"图片数量", Number, 1},
          {"间距", Number, 4},
          {"标题", String},
          {"字体", Font}},
         {"被单击"}},
        {"单选分组框",
         {{"列数", Number, 1},
          {"现行选中项", Number, -1},
          {"单选项", String},
          {"立体边框", Flag, 1},
          {"标题", String},
          {"底色", Number, -16777216},
          {"字体", Font}},
         {"选中项被改变"}},
        {"键值编辑器",
         {{"键值项目", String},
          {"行数", Number, 2},
          {"列数", Number, 2},
          {"当前行", Number, 1},
          {"当前列", Number, 1},
          {"显示设置", Hidden},
          {"显示标题栏", Flag, 1},
          {"自动调整键列尺寸", Flag, 1},
          {"不固定键列", Flag},
          {"下拉列表最大高度", Number, 8},
          {"键设置", Hidden},
          {"可编辑键", Flag, 1},
          {"可添加键", Flag, 1},
          {"可删除键", Flag, 1},
          {"键不可重复", Flag, 1},
          {"键值标题", String},
          {"边框风格", Number, 1},
          {"默认行高度", Number, 24},
          {"默认列宽度", Number, 64},
          {"当前单元格可否编辑", Flag},
          {"自动刷新", Number, 1},
          {"标题栏颜色", Number, -16777216},
          {"固定列数"},
          {"表格宽度"},
          {"表格高度"},
          {"表格线宽度", Number, 1},
          {"首可见行", Number, 1},
          {"首可见列"},
          {"表格设置", Hidden},
          {"显示固定行表格线", Flag, 1},
          {"显示固定列表格线", Flag, 1},
          {"显示横向表格线", Flag, 1},
          {"显示纵向表格线", Flag, 1},
          {"区域选择", Flag},
          {"高亮选中", Flag, 1},
          {"可调整行高", Flag},
          {"可调整列宽", Flag, 1},
          {"可调整行位置", Flag},
          {""},
          {"允许编辑", Flag, 1},
          {"Tab键移动焦点", Flag},
          {"整行选择", Flag},
          {"总是显示编辑框", Flag, 1},
          {"滚动条跟踪", Flag, 1},
          {"滚动条", Number, 2},
          {"可见行数"},
          {"可见列数"},
          {"立体风格", Flag, 1},
          {"底色", Number, -16777211},
          {"字体", Font}},
         {"编辑按钮被按下", "列表被下拉", "文本被改变", "文本正在被改变", "数据被确认", "刷新表格",
          "取掩码", "取文本", "行被删除", "选中表格被改变", "置文本", "首可见行或首可见列被改变",
          "表格被单击", "表格被双击"}},
        {},
        {"热键框",
         {{"键"},
          {"功能键"},
          {"自动添加Shift键", Flag},
          {"自动添加Ctrl键", Flag},
          {"自动添加Alt键", Flag},
          {"编辑键", Flag},
          {"屏蔽键", Hidden},
          {"屏蔽非功能键", Flag},
          {"屏蔽Shift键", Flag},
          {"屏蔽Ctrl键", Flag},
          {"屏蔽Alt键", Flag},
          {"屏蔽Ctrl和Shift键", Flag},
          {"屏蔽Alt和Shift键", Flag},
          {"屏蔽Ctrl和Alt键", Flag},
          {"屏蔽Ctrl和Alt和Shift键", Flag}},
         {"热键被改变"}},
        {"打开图片文件对话框",
         {{"文件名", String},
          {"过滤器", String},
          {"初始过滤器"},
          {"初始目录", String},
          {"默认文件后缀", String},
          {"创建时提示", Flag},
          {"文件必须存在", Flag, 1},
          {"目录必须存在", Flag, 1}},
         {}},
        {"滚动框",
         {{"边框"},
          {"自动调整滚动条", Flag, 1},
          {"自动调整尺寸", Flag},
          {"横向滚动条", Hidden},
          {"显示横向滚动条", Flag, 1},
          {"横向滚动条尺寸"},
          {"横向滚动条位置"},
          {"纵向滚动条", Hidden},
          {"显示纵向滚动条", Flag, 1},
          {"纵向滚动条尺寸"},
          {"纵向滚动条位置"},
          {"底色", Number, -16777216}},
         {}},
        {"高级分隔条",
         {{"对齐", Number, 3},
          {"最小尺寸", Number, 30},
          {"自动吸附", Flag, 1},
          {"移动时显示方式", Number, 3},
          {"默认渐变起始颜色", Number, 0xfafafa},
          {"默认渐结束始颜色", Number, 0xcacaca},
          {"高亮渐变起始颜色", Number, 0xffeecc},
          {"高亮渐变结束颜色", Number, 0xeeaa66},
          {"渐变速度", Number, 10}},
         {"正在改变大小", "被移动"}},
        {"VCL分割条",
         {{"对齐", Number, 3},
          {"斜边", Flag},
          {"底色", Number, -16777201},
          {"最小尺寸", Number, 30},
          {"自动吸附", Flag, 1},
          {"移动时显示方式", Number, 3}},
         {"正在改变大小", "被移动"}},
        {"单一实例", {{"标识文本", String}, {"实例已存在", Flag}}, {}},
        {"GIF动画按钮",
         {{"标题", String},
          {"标题字体", Font},
          {"标题颜色", Number, -16777216},
          {"图片1", Data},
          {"图片2", Data},
          {"图片位置"},
          {"边距", Number, -1},
          {"间距", Number, 5}},
         {"被单击"}}};
    return entries;
}
template <class Catalog> void addWidgets(Catalog &c, const QVector<Definition> &types) {
    for (int id = 1; id < types.size(); ++id) {
        const auto &spec = types.at(id);
        c.types << spec.name;
        if (!*spec.name)
            continue;
        c.widgetTypes.insert(id);
        c.props[id] = QStringList{"左边", "顶边", "宽度", "高度", "标记", "可视", "禁止", "鼠标指针"};
        c.propTypes[id] =
            QStringList{"整数型", "整数型", "整数型", "整数型", "文本型", "逻辑型", "逻辑型", "字节集"};
        for (const auto &field : spec.fields) {
            const char *const names[] = {"整数型", "逻辑型", "文本型", "字节集", "字体", ""};
            c.props[id] << field.name;
            c.propTypes[id] << names[field.type];
        }
        if (!spec.events.isEmpty())
            c.events[id] = spec.events;
    }
}
} // namespace e::vcl

#ifdef QT_WIDGETS_LIB
#include "events.hpp"
#include <optional>
namespace e::rt {
class VclProperties {
    QStringList eventNames;
    QHash<QString, EventHandler> handlers;
    QHash<QString, vcl::Type> types;

protected:
    QVariantMap props;
    VclProperties(int id, const vcl::Definition &spec, const QJsonObject &settings, const QVariantMap &raw)
        : eventNames(spec.events), type(id) {
        for (const auto &field : spec.fields) {
            QString key = field.name;
            // The old mask editor uses a second pair of identically named
            // fields for its bevel. Preserve the geometry names for QWidget.
            if (key.isEmpty() || key == "左边" || key == "顶边")
                continue;
            types.insert(key, field.type);
            auto value = raw.value(key);
            if (settings.contains(key) &&
                !(value.isValid() && key == "标题" && settings[key].toString().isEmpty()))
                value = settings[key].toVariant();
            switch (field.type) {
                case vcl::String:
                    props[key] = value.toString();
                    break;
                case vcl::Number:
                    props[key] = value.isValid() ? value.toInt() : field.initial;
                    break;
                case vcl::Flag:
                    props[key] = value.isValid() ? (value.toString() == "真" ||
                                                    value.toString() == "true" || value.toInt() != 0)
                                                 : bool(field.initial);
                    break;
                case vcl::Data:
                case vcl::Font:
                    props[key] = value.type() == QVariant::ByteArray
                                     ? value.toByteArray()
                                     : QByteArray::fromBase64(value.toString().toLatin1());
                    break;
                case vcl::Hidden:
                    break;
            }
        }
    }
    int num(const QString &key) const { return props.value(key).toInt(); }
    bool yes(const QString &key) const { return props.value(key).toBool(); }
    QString strVal(const QString &key) const { return props.value(key).toString(); }
    QByteArray blob(const QString &key) const { return props.value(key).toByteArray(); }
    int notify(const QString &key, QVariantList &args) {
        auto callback = handlers.value(key);
        return callback ? callback(&args) : -1;
    }
    int fire(const QString &key, QVariantList args = {}) { return notify(key, args); }
    bool bound(const QString &key) const { return handlers.contains(key); }
    QString response(const QString &event, QVariantList args, const QString &fallback) {
        auto n = args.size();
        return notify(event, args) > 0 && args.size() > n ? args.last().toString() : fallback;
    }
    virtual QVariant get(const QString &key) const { return props.value(key); }
    virtual void changed(const QString &) {}

public:
    const int type;
    virtual ~VclProperties() = default;
    virtual std::optional<QVariant> command(int, const QVariantList &) { return std::nullopt; }
    bool bind(const QString &event, EventHandler handler) {
        if (!eventNames.contains(event))
            return false;
        handlers[event] = std::move(handler);
        return true;
    }
    bool binary(const QString &key) const {
        return types.value(key) == vcl::Data || types.value(key) == vcl::Font;
    }
    std::optional<QByteArray> readBytes(const QString &key) const {
        if (!binary(key))
            return std::nullopt;
        return get(key).toByteArray();
    }
    bool writeBytes(const QString &key, const QByteArray &bytes) {
        if (!binary(key))
            return false;
        if (types.value(key) == vcl::Font && bytes.size() != 60)
            return false;
        props[key] = bytes;
        changed(key);
        return true;
    }
    std::optional<QString> read(const QString &key) const {
        if (!types.contains(key) || binary(key))
            return std::nullopt;
        auto v = get(key);
        if (types.value(key) == vcl::Flag)
            return v.toBool() ? "真" : "假";
        return v.toString();
    }
    bool write(const QString &key, const QString &value) {
        if (!types.contains(key) || binary(key))
            return false;
        if (types.value(key) == vcl::Flag)
            props[key] = value == "真" || value.toInt() != 0;
        else if (types.value(key) == vcl::Number)
            props[key] = value.toInt();
        else
            props[key] = value;
        changed(key);
        return true;
    }
};

// Delphi masks use L for letters and A for alphanumerics. The second
// semicolon field controls whether fixed punctuation is retained in Text.
inline QString vclInputMask(const QString &mask) {
    if (mask.isEmpty())
        return {};
    auto pattern = mask.section(';', 0, 0).left(2048);
    QString result;
    for (int i = 0; i < pattern.size(); ++i) {
        auto c = pattern.at(i);
        if (c == '\\' && i + 1 < pattern.size()) {
            result += c;
            result += pattern.at(++i);
            continue;
        }
        if (c == '<' && i + 1 < pattern.size() && pattern.at(i + 1) == '>') {
            result += '!';
            ++i;
            continue;
        }
        if (c == '!')
            continue;
        if (c == '/')
            c = '-';
        else if (c == 'L')
            c = 'A';
        else if (c == 'l')
            c = 'a';
        else if (c == 'A')
            c = 'N';
        else if (c == 'a')
            c = 'n';
        else if (c == 'C')
            c = 'X';
        else if (c == 'c')
            c = 'x';
        else if (QString("NnXxDdHhBb[]{}").contains(c))
            result += '\\';
        result += c;
    }
    auto placeholder = mask.section(';', 2, 2).left(1);
    return result + ";" + (placeholder.isEmpty() ? "_" : placeholder);
}
QWidget *makeVclBase(const QString &kind, const QJsonObject &settings, QWidget *parent);
bool bindVclBase(QObject *object, const QString &event, EventHandler handler);
std::optional<QString> readVclBase(QObject *object, const QString &key);
bool writeVclBase(QObject *object, const QString &key, const QString &value);
std::optional<QByteArray> vclbaseBytes(QObject *object, const QString &key);
bool writeVclBaseBytes(QObject *object, const QString &key, const QByteArray &value);
std::optional<QVariant> vclbaseCommand(QObject *object, int op, const QVariantList &args);
} // namespace e::rt
#endif
