#include "wire.hpp"
#include <QLocale>
#include <cmath>

namespace e {
namespace {
using Value = QJsonValue;
using Cells = QVector<Value>;
const Value missing(Value::Undefined);
const QStringList mainFields{"格式", "版本", "类型", "名称"};
const QStringList settings{"说明", "标识", "库版本", "模块名称",   "初始化子程序", "编译目标", "宏定义",
                           "源码", "窗口", "支持库", "源码支持库", "资源",         "模块"};
const QStringList paths{"源码", "窗口", "支持库", "源码支持库", "资源"};
const QVector<QStringList> sharedNames{{"命令编号", "英文名", "成员命令", "命令平台"},
                                       {"类型编号", "类型英文名"}};
const QStringList declarations{"全局变量", "数据类型", "DLL命令", "常量资源", "程序集"};
const QStringList patches{"索引", "块", "命令引用", "变量引用", "常量引用", "指令"};

// Fixed columns for information needed to re-create .e/.ec files. Children
// get their own sections instead of occupying a cell in their parent's row.
struct Table {
    QStringList columns;
    QMap<Str, const Table *> children{};
    Str implicit{}; // the first child table is identified by indentation
};
const Table variable{{"编号", "名称", "标志", "数组"}};
const Table constant{{"编号", "名称", "标志"}};
const Table command{{"编号", "名称", "标志"}, {{"参数", &variable}}, "参数"};
const Table type{{"编号", "名称", "标志"}, {{"成员", &variable}}, "成员"};
const Table method{{"编号", "名称", "标志", "所属"}, {{"参数", &variable}, {"变量", &variable}}, "参数"};
const Table unit{{"编号", "名称", "文件", "基类", "窗口", "方法顺序"},
                 {{"子程序", &method}, {"变量", &variable}},
                 "子程序"};
const Table layout{{},
                   {{"全局变量", &variable},
                    {"常量资源", &constant},
                    {"DLL命令", &command},
                    {"数据类型", &type},
                    {"程序集", &unit}}};
const Table reference{{"路径", "名称"}};
const Table project{{}, {{"模块", &reference}}};

bool id(const Value &v) {
    auto n = v.toDouble(-1);
    return n >= 0 && n <= 0xffffffffu && n == Id(n);
}
bool valid(const Str &key, const Value &value) {
    if (key == "名称" || key == "路径" || key == "数组" || key == "文件" || key == "方法顺序")
        return value.isString();
    return id(value);
}
Value fallback(const Str &key, const Json &record, const Value &owner) {
    if (key == "编号")
        return missing;
    // Imported .ec files often have no symbol name. The importer synthesizes
    // a deterministic name from the identifier. Only omit that exact name.
    if (key == "名称")
        return symbolPlaceholder(Id(record.value("编号").toDouble()));
    if (key == "所属")
        return owner;
    if (key == "数组" || key == "文件")
        return "";
    if (key == "方法顺序") {
        Bytes order;
        for (const auto &entry : record.value("子程序").toArray()) {
            const auto n = entry.toObject().value("编号");
            if (!id(n))
                return missing;
            order += wire::dword(Id(n.toDouble()));
        }
        return wire::bin(order);
    }
    return 0;
}

// Cells use the same quoted text, logical values and brace lists as .ecc.
// Blank columns are absent. Explicit empty strings and nulls survive editing.
bool numeric(const Str &s) {
    if (s.isEmpty() || (!s[0].isDigit() && s[0] != '-'))
        return false;
    for (auto c : s)
        if (!c.isDigit() && c != '.' && c != 'e' && c != 'E' && c != '-' && c != '+')
            return false;
    return true;
}
bool heading(const Str &s) {
    return s.startsWith('.') && !s.startsWith("../") && !s.startsWith("./") && s != ".";
}
const int maxDepth = 64;
Str cell(const Value &v, bool binary = false, bool key = false, int depth = 0) {
    require(depth <= maxDepth, "工程字段嵌套过深");
    if (v.isUndefined())
        return {};
    if (v.isNull())
        return "空值";
    if (v.isBool())
        return v.toBool() ? "真" : "假";
    if (v.isDouble()) {
        require(std::isfinite(v.toDouble()), "工程数值必须有限");
        return id(v) ? Str::number(Id(v.toDouble()))
                     : Str::number(v.toDouble(), 'g', QLocale::FloatingPointShortest);
    }
    if (v.isArray()) {
        QStringList items;
        for (const auto &item : v.toArray())
            items.append(cell(item, binary, false, depth + 1));
        return "{" + items.join(", ") + "}";
    }
    require(v.isString(), "工程记录需要单独一行");
    const auto s = v.toString();
    // Keep ordinary settings readable. Only lossless binary fields in the
    // restoration section use the shorter encoding, never user source.
    if (binary && s.size() >= 64 && s.size() % 2 == 0) {
        const auto bytes = Bytes::fromHex(s.toLatin1());
        if (Str::fromLatin1(bytes.toHex()) == s)
            return "~" + Str::fromLatin1(bytes.toBase64());
    }
    if (s.isEmpty() || s.trimmed() != s || s == "." || heading(s) || numeric(s) || s == "真" || s == "假" ||
        s == "空值" || s == "映射" || s == "分组" || s.startsWith('~') || s.startsWith('(') ||
        s.startsWith('"') || s.startsWith("“") || s.contains(',') || s.contains('{') || s.contains('}') ||
        s.contains('\n') || s.contains('\r') || s.contains('\t') || s.contains(QChar::Null) ||
        s.endsWith('\\') || (key && (s.contains(' ') || s.startsWith('/') || s.startsWith("./"))))
        return quote(s);
    return s;
}
Str joined(const Cells &values, bool binary = false) {
    Str result;
    int count = values.size();
    while (count && values[count - 1].isUndefined())
        --count;
    for (int i = 0; i < count; ++i) {
        if (i)
            result += values[i].isUndefined() ? "," : ", ";
        result += cell(values[i], binary);
    }
    return result;
}

class Row {
    const Str &s;
    int pos = 0;
    void spaces() {
        while (pos < s.size() && s[pos] == ' ')
            ++pos;
    }
    Value value(int depth) {
        require(depth <= maxDepth, "工程列表嵌套过深");
        spaces();
        if (pos == s.size() || s[pos] == ',')
            return missing;
        if (s[pos] == '{') {
            ++pos;
            List list;
            spaces();
            if (pos == s.size() || s[pos] != '}') {
                for (;;) {
                    const auto item = value(depth + 1);
                    require(!item.isUndefined(), "列表元素不能为空");
                    list.append(item);
                    spaces();
                    if (pos == s.size() || s[pos] != ',')
                        break;
                    ++pos;
                }
            }
            require(pos < s.size() && s[pos] == '}', "列表缺少右花括号");
            ++pos;
            return list;
        }
        if (s[pos] == '"' || s[pos] == QChar(0x201c))
            return quoted();
        const int start = pos;
        while (pos < s.size() && s[pos] != ',' && s[pos] != '}')
            ++pos;
        const auto word = s.mid(start, pos - start).trimmed();
        require(!word.isEmpty(), "空白字段");
        if (word == "真")
            return true;
        if (word == "假")
            return false;
        if (word == "空值")
            return Value::Null;
        if (word.startsWith('~')) {
            auto data = Bytes::fromBase64(word.mid(1).toLatin1());
            require(word == "~" + Str::fromLatin1(data.toBase64()), "二进制字段无效");
            return wire::bin(data);
        }
        if (numeric(word)) {
            bool ok;
            auto number = word.toDouble(&ok);
            require(ok && std::isfinite(number), "无效数值 " + word.left(40));
            return number;
        }
        return word;
    }
    Str quoted() {
        const int start = pos++;
        const bool ascii = s[start] == '"';
        for (; pos < s.size(); ++pos) {
            if (ascii && s[pos] == '\\') {
                ++pos;
                continue;
            }
            if (s[pos] == (ascii ? QChar('"') : QChar(0x201d))) {
                ++pos;
                return unquote(s.mid(start, pos - start));
            }
        }
        fail("文本引号没有闭合");
    }

public:
    explicit Row(const Str &line) : s(line) {}
    Str name() {
        ++pos; // dot
        Str key;
        if (pos < s.size() && (s[pos] == '"' || s[pos] == QChar(0x201c)))
            key = quoted();
        else {
            while (pos < s.size() && s[pos] != ' ')
                ++pos;
            key = s.mid(1, pos - 1);
        }
        require(pos > 1 && (pos == s.size() || s[pos] == ' '), "无效的分段名称");
        spaces();
        return key;
    }
    Str rest() const { return s.mid(pos); }
    Cells read() {
        Cells result;
        for (;;) {
            result.append(value(0));
            spaces();
            if (pos == s.size())
                return result;
            require(s[pos] == ',', "列之间需要逗号");
            ++pos;
        }
    }
};

// For support-library and module metadata, factor the column names out of
// the records. A child list (e.g. 枚举成员) stays under the row it belongs to.
QStringList ordered(QStringList keys, const QStringList &first) {
    for (auto i = first.crbegin(); i != first.crend(); ++i)
        if (keys.removeOne(*i))
            keys.prepend(*i);
    return keys;
}
QStringList columns(const List &items) {
    QSet<Str> keys;
    for (const auto &item : items) {
        if (!item.isObject())
            return {};
        const auto obj = item.toObject();
        for (auto it = obj.begin(); it != obj.end(); ++it)
            if (!it->isArray() && !it->isObject())
                keys.insert(it.key());
    }
    QStringList names = keys.values();
    names.sort();
    return ordered(names, {"编号", "名称", "英文名", "路径", "段", "可选", "段名"});
}
bool standard(const Table &table, const Json &obj) {
    if (&table == &reference)
        return obj.value("路径").isString() && (!obj.contains("名称") || obj.value("名称").isString());
    for (const auto &key : table.columns)
        if (!valid(key, obj.value(key)))
            return false;
    for (const auto &key : table.children.keys())
        if (!obj.value(key).isArray())
            return false;
    return &table != &method || obj.contains("行属性");
}
bool patch(const Json &obj) {
    if (obj.size() != 3 || !obj.value("输入").isString() || !id(obj.value("长度")) ||
        !obj.value("差异").isArray())
        return false;
    for (const auto &v : obj.value("差异").toArray()) {
        const auto row = v.toArray();
        if (row.size() != 2 || !id(row.at(0)) || !row.at(1).isString())
            return false;
    }
    return true;
}
bool inlineValue(const Value &v, int depth = 0) {
    if (v.isObject() || depth > maxDepth)
        return false;
    if (v.isArray())
        for (const auto &item : v.toArray())
            if (!inlineValue(item, depth + 1))
                return false;
    return true;
}
bool flat(const Json &obj) {
    for (auto i = obj.begin(); i != obj.end(); ++i)
        if (!inlineValue(i.value()))
            return false;
    return true;
}

class Writer {
    Str out;
    bool binary = false;
    void line(int depth, const Str &s) {
        require(depth <= maxDepth, "工程分段嵌套过深");
        const Str indent(depth * 2, ' ');
        out += indent;
        // Fold long reconstruction data without splitting a Unicode character.
        int pos = 0;
        while (binary && s.size() - pos > 144) {
            int length = s[pos + 143].isHighSurrogate() ? 143 : 144;
            out += s.mid(pos, length) + "\\\n" + indent + "|";
            pos += length;
        }
        out += s.mid(pos) + '\n';
    }
    // Several support-library catalogs describe the same command by name.
    // Write its name once, followed by the available columns in this file.
    void catalogs(const Json &obj, QStringList &skip) {
        for (const auto &group : sharedNames) {
            QStringList names;
            QMap<Str, Cells> rows;
            for (const auto &key : group) {
                const auto v = obj.value(key);
                if (!v.isObject() || !flat(v.toObject()))
                    continue;
                names.append(key);
                const auto data = v.toObject();
                for (auto it = data.begin(); it != data.end(); ++it) {
                    auto &row = rows[it.key()];
                    if (row.isEmpty())
                        row.append(it.key());
                    while (row.size() < names.size())
                        row.append(missing);
                    row.append(it.value());
                }
            }
            if (names.size() < 2)
                continue;
            out += '\n';
            line(0, ".映射 " + names.join(", "));
            for (const auto &row : rows)
                line(0, joined(row));
            skip += names;
        }
    }
    void records(const List &items, int depth, const Table *table, const QStringList &names,
                 const Value &owner) {
        for (const auto &item : items) {
            if (!item.isObject()) {
                require(!table || (table == &reference && item.isString()), "无效的工程记录");
                if (inlineValue(item))
                    line(depth, cell(item, binary));
                else {
                    line(depth, "{");
                    records(item.toArray(), depth + 1, nullptr, {}, missing);
                    line(depth, "}");
                }
                continue;
            }
            const auto record = item.toObject();
            if (names.isEmpty() || (table && !standard(*table, record))) {
                // An atypical record can omit even a normally required
                // column. Preserve its exact set of fields.
                line(depth, ".");
                fields(record, depth + 1, nullptr);
                continue;
            }
            Cells row;
            for (const auto &name : names) {
                auto x = record.value(name);
                if (x.isObject() || x.isArray() ||
                    (table && table != &reference && x == fallback(name, record, owner)))
                    x = missing;
                row.append(x);
            }
            auto text = joined(row, binary);
            // A bare path is a string. An explicit second column, even
            // when empty, denotes a reference with optional nested metadata.
            if (table == &reference && row.last().isUndefined())
                text += ',';
            line(depth, text.isEmpty() ? "." : text);
            fields(record, depth + 1, table, names);
        }
    }
    void fields(const Json &obj, int depth, const Table *parent, QStringList skip = {}) {
        auto keys = ordered(obj.keys(), parent == &layout ? declarations
                                        : depth == 0      ? settings
                                                          : QStringList{});
        if (parent && !parent->implicit.isEmpty() && keys.removeOne(parent->implicit))
            keys.prepend(parent->implicit);
        bool catalogsWritten = false;
        for (const auto &key : keys) {
            if (!depth && !catalogsWritten && !settings.contains(key) && !skip.contains(key)) {
                catalogs(obj, skip);
                catalogsWritten = true;
            }
            const auto v = obj.value(key);
            if (skip.contains(key) && (!depth || (!v.isArray() && !v.isObject())))
                continue;
            const auto table = parent ? parent->children.value(key) : nullptr;
            if (table && parent != &layout && parent != &project && v.toArray().isEmpty())
                continue;
            if (parent == &method && key == "行属性" && v.isNull())
                continue;
            if (!depth && key == "宏定义")
                require(v.isObject(), "工程宏定义应按名称和值分列");
            if (table)
                require(v.isArray(), "无效的还原表 " + key);
            const auto title = "." + cell(key, false, true);
            if (depth == 0 && (v.isArray() || v.isObject()))
                out += '\n';
            if (parent == &method && patches.contains(key) && patch(v.toObject())) {
                const auto fix = v.toObject();
                line(depth,
                     title + " " + joined({fix.value("输入"), fix.value("长度"), fix.value("差异")}, true));
            } else if (v.isArray()) {
                const auto items = v.toArray();
                const auto names = table ? table->columns : columns(items);
                Str header = title;
                if (!table && !names.isEmpty()) {
                    Cells labels;
                    for (const auto &name : names)
                        labels.append(name);
                    header += " (" + joined(labels) + ")";
                }
                if (!table || key != parent->implicit)
                    line(depth, header);
                records(items, depth, table, names, obj.value("编号"));
            } else if (v.isObject()) {
                const auto entries = v.toObject();
                if (!flat(entries)) {
                    line(depth, title + " 分组");
                    fields(entries, depth + 1, nullptr);
                    continue;
                }
                line(depth, depth == 0 && key == "宏定义" ? title : title + " 映射");
                for (auto it = entries.begin(); it != entries.end(); ++it)
                    line(depth, joined({it.key(), it.value()}, binary));
            } else
                line(depth, title + " " + cell(v, binary));
        }
    }

public:
    Bytes write(const Json &index) {
        require(index.value("格式") == "易工程" && index.value("版本") == projectVersion,
                "不支持的工程格式或版本");
        line(0, ".易工程 " + joined({projectVersion, index.value("类型"), index.value("名称")}));
        fields(index, 0, &project, mainFields + QStringList{"原格式"});
        if (index.contains("原格式")) {
            require(index.value("原格式").isObject(), "原格式需要还原信息");
            binary = true;
            out += '\n';
            line(0, ".原格式");
            fields(index.value("原格式").toObject(), 1, &layout);
        }
        return out.toUtf8();
    }
};

class Reader {
    const QStringList lines;
    Str text;
    int next = 0, first = 0, depth = -1;
    void advance() {
        depth = -1;
        while (next < lines.size()) {
            first = next + 1;
            auto s = lines[next++];
            if (s.endsWith('\r'))
                s.chop(1);
            if (s.trimmed().isEmpty())
                continue;
            int indent = 0;
            while (indent < s.size() && s[indent] == ' ')
                ++indent;
            require(indent % 2 == 0 && s[indent] != '\t' && indent / 2 <= maxDepth,
                    "每级分段使用两个空格缩进");
            depth = indent / 2;
            text = s.mid(indent);
            while (text.endsWith('\\')) {
                require(next < lines.size() && lines[next].startsWith(Str(indent, ' ') + "|"),
                        "续行需要以 | 开头");
                text.chop(1);
                text += lines[next++].mid(indent + 1);
                if (text.endsWith('\r'))
                    text.chop(1);
            }
            text = text.trimmed();
            return;
        }
    }
    void maps(Json &obj, int level, const QStringList &names) {
        QVector<Json> columns(names.size());
        QSet<Str> seen;
        advance();
        while (depth == level && !heading(text)) {
            const auto values = Row(text).read();
            require(values.size() > 1 && values.size() <= names.size() + 1 && values.first().isString() &&
                        !values.last().isUndefined(),
                    names.join("、") + " 需要名称和值");
            const auto key = values.first().toString();
            require(!seen.contains(key), "重复名称 " + key);
            seen.insert(key);
            for (int i = 1; i < values.size(); ++i)
                if (!values[i].isUndefined())
                    columns[i - 1][key] = values[i];
            advance();
        }
        for (int i = 0; i < names.size(); ++i)
            obj[names[i]] = columns[i];
    }
    List records(int level, const Table *table, const QStringList &names, const Value &owner) {
        List result;
        while (depth == level && !heading(text) && text != "}") {
            if (text == "{" && names.isEmpty()) {
                advance();
                result.append(records(level + 1, nullptr, {}, missing));
                require(depth == level && text == "}", "嵌套列表缺少右花括号");
                advance();
                continue;
            }
            if (text == ".") {
                advance();
                Json record;
                fields(record, level + 1, nullptr);
                result.append(record);
                continue;
            }
            auto values = Row(text).read();
            if (names.isEmpty() || (table == &reference && values.size() == 1)) {
                require(values.size() == 1 && !values.first().isUndefined(),
                        "每行只能写一项，含逗号的文本请加引号");
                if (table == &reference)
                    require(values.first().isString(), "模块需要工程路径");
                result.append(values.first());
                advance();
                continue;
            }
            require(values.size() <= names.size(), "记录超出列数");
            Json record;
            for (int i = 0; i < values.size(); ++i) {
                const auto &key = names[i];
                if (values[i].isUndefined())
                    continue;
                require(!table || valid(key, values[i]), "无效的" + key + "列");
                record[key] = values[i];
            }
            if (table == &reference)
                require(record.contains("路径"), "模块需要工程路径");
            else if (table)
                require(record.contains("编号"), "记录需要编号");
            advance();
            fields(record, level + 1, table);
            if (table && table != &reference) {
                for (const auto &key : table->children.keys())
                    if (!record.contains(key))
                        record[key] = List{};
                if (table == &method && !record.contains("行属性"))
                    record["行属性"] = Value::Null;
                // Method order is computed only after reading all children.
                for (const auto &key : names)
                    if (!record.contains(key)) {
                        auto v = fallback(key, record, owner);
                        require(valid(key, v), "无法推导" + key + "列");
                        record[key] = v;
                    }
            }
            result.append(record);
        }
        return result;
    }
    void fields(Json &obj, int level, const Table *parent) {
        if (depth == level && parent && !parent->implicit.isEmpty() && !heading(text)) {
            const auto table = parent->children.value(parent->implicit);
            obj[parent->implicit] = records(level, table, table->columns, obj.value("编号"));
        }
        while (depth == level && heading(text)) {
            Row row(text);
            const auto key = row.name();
            const auto rest = row.rest();
            const auto table = parent ? parent->children.value(key) : nullptr;
            if (!level && text.startsWith(".映射 ")) {
                QStringList names;
                for (const auto &name : row.read()) {
                    const auto label = name.toString();
                    require(!label.isEmpty() && !obj.contains(label) && !names.contains(label) &&
                                !mainFields.contains(label) && label != "原格式",
                            "映射列名无效或重复 " + label);
                    names.append(label);
                }
                maps(obj, level, names);
                continue;
            }
            require(!obj.contains(key) && (!parent || !parent->columns.contains(key)) &&
                        (level || (!mainFields.contains(key) && key != "易工程")),
                    "重复分段 " + key);
            if (table)
                require(rest.isEmpty(), "固定分段不接受自定义列 " + key);
            bool original = !level && key == "原格式";
            if (original)
                require(rest.isEmpty(), "原格式分段标题无效");
            if (!level && paths.contains(key))
                require(rest.isEmpty(), key + " 分段应每行列出一个路径");
            if (!level && key == "宏定义")
                require(rest.isEmpty() || rest == "映射", "宏定义应按名称和值分列");
            if (original || rest == "分组") {
                advance();
                Json data;
                fields(data, level + 1, original ? &layout : nullptr);
                obj[key] = data;
            } else if (rest == "映射" || (!level && key == "宏定义" && rest.isEmpty())) {
                maps(obj, level, {key});
            } else if (rest.isEmpty() || rest.startsWith('(')) {
                QStringList names;
                if (table)
                    names = table->columns;
                else if (!rest.isEmpty()) {
                    require(rest.endsWith(')'), "列名缺少右括号");
                    const auto labels = Row(rest.mid(1, rest.size() - 2)).read();
                    for (const auto &label : labels) {
                        require(label.isString() && !names.contains(label.toString()), "列名无效或重复");
                        names.append(label.toString());
                    }
                }
                advance();
                obj[key] = records(level, table, names, obj.value("编号"));
            } else {
                const auto values = row.read();
                if (parent == &method && patches.contains(key) && values.size() == 3) {
                    Json fix{{"输入", values[0]}, {"长度", values[1]}, {"差异", values[2]}};
                    require(patch(fix), "无效的还原修正 " + key);
                    obj[key] = fix;
                } else {
                    require(values.size() == 1 && !values.first().isUndefined(), "分段值应为单列 " + key);
                    obj[key] = values.first();
                }
                advance();
            }
        }
        require(depth < level, "分段缩进有误，或记录缺少所属分段");
    }

public:
    explicit Reader(const Str &source) : lines(source.split('\n')) {}
    Json read() {
        try {
            advance();
            require(depth == 0 && text.startsWith(".易工程 "), "需要 .易工程 分段文本");
            Row header(text);
            header.name();
            const auto values = header.read();
            require(values.size() <= 3 && values[0] == projectVersion, "不支持的工程格式或版本");
            Json obj{{"格式", "易工程"}, {"版本", projectVersion}};
            if (values.size() >= 2)
                obj["类型"] = values[1];
            if (values.size() == 3)
                obj["名称"] = values[2];
            advance();
            fields(obj, 0, &project);
            return obj;
        } catch (const Error &error) {
            fail(Str("工程第 %1 行  ").arg(first) + error.message);
        }
    }
};
} // namespace

Bytes projectText(const Json &index) {
    return Writer().write(index);
}
Json readProjectIndex(const Bytes &bytes) {
    return Reader(utf8(bytes)).read();
}
} // namespace e
