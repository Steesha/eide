#include "editor/rows.hpp"
#include "edit_language.hpp"
#include <QColor>
#include <QTextBlock>

namespace e::ide::table {
const QMap<Str, QStringList> columnNames{
    {"程序集", {"程序集名", "基类", "公开", "备 注"}},
    {"类变量", {"类变量名", "类 型", "静态", "数 组", "备 注"}},
    {"类", {"类 名", "基类", "公开", "终结", "备 注"}},
    {"子程序", {"子程序名", "返回值类型", "公开", "易包", "备 注"}},
    {"程序集变量", {"程序集变量名", "类 型", "静态", "数 组", "备 注"}},
    {"全局变量", {"全局变量名", "类 型", "公开", "数 组", "备 注"}},
    {"局部变量", {"局部变量名", "类 型", "静态", "数 组", "备 注"}},
    {"参数", {"参数名", "类 型", "参考", "可空", "数组", "备 注"}},
    {"DLL命令", {"Dll命令名", "返回值类型", "公开", "备 注", "库文件名：", "在库中对应命令名："}},
    {"外部命令", {"外部命令名", "返回值类型", "动态库文件名", "入口名", "平台", "公开", "备 注"}},
    {"数据类型", {"数据类型名", "公开", "备 注"}},
    {"成员", {"成员名", "类 型", "传址", "数组", "备 注"}},
    {"常量", {"常量名", "常量值", "公开", "备 注"}},
    {"图片", {"图片名", "资源文件", "公开", "备 注"}},
    {"声音", {"声音名", "资源文件", "公开", "备 注"}}};
QColor header(const Str &tag) {
    if (tag == "子程序" || tag == "参数" || tag == "DLL命令" || tag == "数据类型" || tag == "成员")
        return QColor("#e6eee4");
    if (tag == "局部变量" || tag == "程序集变量")
        return QColor("#dbe5ef");
    return QColor("#eaeaea");
}
const QStringList classMethodTitles{"子程序名", "返回值类型", "公开", "易包", "重写", "终结", "备 注"};
bool conditionalStart(const Str &tag) {
    return tag == "#if" || tag == "#ifdef" || tag == "#ifndef";
}
bool conditionalBranch(const Str &tag) {
    return tag == "#else" || tag == "#elif";
}
static bool hasFlags(const Str &tag) {
    return tag == "类" || tag == "子程序" || tag == "参数";
}
Str flagName(const Str &s) {
    if (s == "覆盖" || s.compare("override", Qt::CaseInsensitive) == 0)
        return "重写";
    if (s == "密封" || s.compare("final", Qt::CaseInsensitive) == 0)
        return "终结";
    if (s == "传址")
        return "参考";
    return s;
}
static QStringList flags(const Line &line) {
    static const QRegularExpression delimiter("[\\s|、]+");
    return line.fields.value(2).split(delimiter, Qt::SkipEmptyParts);
}
static QStringList cells(const Line &l, const QStringList &titles) {
    auto fields = l.fields;
    while (fields.size() < titles.size())
        fields.append(Str{});
    if (hasFlags(l.directive)) {
        auto attrs = flags(l);
        for (int i = 2; i < titles.size() - 1; ++i) {
            fields[i].clear();
            for (auto &attr : attrs)
                if (flagName(attr) == titles[i])
                    fields[i] = attr;
        }
        fields[titles.size() - 1] = l.fields.value(3);
    }
    return fields;
}
Str toggleFlag(const Line &line, const Str &title, int column) {
    auto values = line.fields;
    if (hasFlags(line.directive)) {
        while (values.size() < 3)
            values.append(Str{});
        auto attrs = flags(line);
        auto it = std::find_if(attrs.begin(), attrs.end(),
                               [&](const Str &attr) { return flagName(attr) == title; });
        if (it == attrs.end())
            attrs << title;
        else
            attrs.erase(it);
        values[2] = attrs.join(' ');
    } else {
        while (values.size() <= column)
            values.append(Str{});
        values[column] = values[column].isEmpty() ? title : Str{};
    }
    return declaration(line.longText ? "长文本" : line.directive, values) +
           (line.comment.isEmpty() ? "" : "  ' " + line.comment);
}
bool declarationRow(const Str &text, Line &l) {
    if (!text.trimmed().startsWith('.') && !text.trimmed().startsWith("．"))
        return false;
    try {
        l = splitLine(text, 1, {});
    } catch (const Error &) {
        return false;
    }
    return columnNames.contains(l.directive);
}
bool hasParameters(const Str &tag) {
    return tag == "子程序" || tag == "DLL命令" || tag == "外部命令";
}
Str childTable(const Str &tag) {
    if (hasParameters(tag))
        return "参数";
    if (tag == "数据类型")
        return "成员";
    return {};
}
static bool sameTable(const Str &a, const Str &b) {
    return a == b && childTable(a).isEmpty() && a != "程序集" && a != "类";
}
// The shorter header's notes cell spans the remaining columns of the
// longer one. A long library or entry name widens only the notes area.
static int fitDeclaration(Row &r) {
    int width = 0;
    for (int i = 0; i < r.firstRowSize(); ++i)
        width += r.columns[i].width;
    if (r.dll()) {
        const int span = qMax(width, qMax(r.columns[4].naturalWidth, r.columns[5].naturalWidth));
        r.columns[3].width += span - width;
        r.columns[4].width = r.columns[5].width = span;
        return span;
    }
    return width;
}
static void joinSignature(Row &declaration, Row &details) {
    auto &a = declaration.columns;
    auto &b = details.columns;
    const int notes = declaration.firstRowSize() - 1, other = details.firstRowSize() - 1;
    for (int i = 0; i < qMin(notes, other); ++i)
        a[i].width = b[i].width = qMax(a[i].width, b[i].width);
    // Refit a spanning library name after the shared columns have grown.
    if (declaration.dll())
        a[notes].width = a[notes].naturalWidth;
    int delta = fitDeclaration(declaration) - fitDeclaration(details);
    if (delta > 0)
        b[other].width += delta;
    if (delta < 0) {
        a[notes].width -= delta;
        if (declaration.dll())
            fitDeclaration(declaration);
    }
}
Row tableRow(const Line &l, const Str &text, const QFontMetrics &metrics, bool classMethod) {
    Row row;
    row.tag = l.directive;
    auto titles = classMethod ? classMethodTitles : columnNames.value(row.tag);
    auto values = cells(l, titles);
    if (row.tag == "程序集" && values[1].isEmpty() && values[2].isEmpty())
        titles = QStringList{values[0].contains("窗口") ? "窗口程序集名" : "程序集名", "保  留", "保 留",
                             "备 注"};
    if (row.tag == "局部变量")
        titles[0] = "变量名";
    int end = text.size(), begin = 0;
    QVector<QPair<int, int>> fields;
    auto append = [&](int stop) {
        while (begin < stop && text.at(begin).isSpace())
            ++begin;
        while (stop > begin && text.at(stop - 1).isSpace())
            --stop;
        fields.append({begin, stop});
    };
    for (auto &t : l.tokens) {
        if (t.kind == TokenKind::Directive)
            begin = t.column - 1 + t.length;
        if (t.kind == TokenKind::Comma && fields.size() + 1 < l.fields.size()) {
            append(t.column - 1);
            begin = t.column - 1 + t.length;
        }
        if (t.kind == TokenKind::Comment) {
            end = t.column - 1;
            break;
        }
    }
    append(end);
    for (int i = 0; i < titles.size(); ++i) {
        int slot = i;
        if (row.tag == "DLL命令") {
            static constexpr int fieldsInView[] = {0, 1, 4, 5, 2, 3};
            slot = fieldsInView[i];
        } else if (hasFlags(row.tag) && i >= 2)
            slot = i == titles.size() - 1 ? 3 : 2;
        Column col;
        col.field = slot;
        col.title = titles[i];
        col.value = values.value(row.tag == "DLL命令" ? slot : i);
        if (row.tag == "常量" && i == 1) {
            // Also recognize projects imported before .长文本 was emitted.
            const auto &v = col.value;
            col.longText = (l.longText && v.isEmpty()) ||
                           ((v.startsWith('"') || v.startsWith("“")) &&
                            (l.longText || v.size() > 256 ||
                             (v.startsWith('"') && (v.contains("\\n") || v.contains("\\r")))));
            if (col.longText && !v.isEmpty()) {
                try {
                    unquote(v);
                } catch (const Error &) {
                    col.longText = false;
                }
            }
            if (col.longText)
                col.value = "〈双击编辑长文本〉";
        }
        // Parameters use an array flag, members store editable dimensions.
        const bool dimensions = row.tag == "成员" && i == 3;
        col.check = !dimensions &&
                    QStringList{"公开", "易包", "参考", "可空", "静态", "数组", "重写", "终结"}.contains(
                        flagName(col.title));
        col.missing = slot >= fields.size();
        auto span = fields.value(slot, {end, end});
        col.begin = span.first;
        col.end = span.second;
        if ((row.tag == "DLL命令" && i >= 4) || dimensions || col.title == "备 注") {
            const auto &v = col.value;
            if (v.size() >= 2 &&
                ((v.startsWith('"') && v.endsWith('"')) || (v.startsWith("“") && v.endsWith("”")))) {
                // Leave delimiters in the source buffer, outside the cell.
                ++col.begin;
                --col.end;
                col.value = v.mid(1, v.size() - 2);
                col.quoted = true;
            }
        }
        int width = qMax(metrics.horizontalAdvance(col.title), metrics.horizontalAdvance(col.value)) + 12;
        if (i == titles.size() - 1 && row.tag == "子程序")
            width = qMax(78, width);
        if (row.tag == "程序集" && i == 1)
            width = qMax(54, width);
        col.naturalWidth = qMax(36, width);
        row.columns.append(col);
    }
    return row;
}

int leading(const Str &line) {
    int n = 0;
    while (n < line.size() && line[n].isSpace())
        ++n;
    return n;
}

TableMetrics arrange(QVector<Row> &rows, const QTextDocument &document, const QFontMetrics &metrics,
                     const CompletionIndex *symbols, const Str &file, int focusedRow) {
    TableMetrics result;
    bool conditional = symbols && symbols->conditional(file);
    int number = 0;
    bool activeClass = false, branchClass = false;
    QVector<bool> enclosingClasses;
    for (int i = 0; i < rows.size();) {
        auto &r = rows[i];
        r.hidden =
            !r.disabled && (r.tag == "版本" || (r.tag == "支持库" && !conditional)) && i + 1 < rows.size();
        if (conditionalStart(r.tag))
            enclosingClasses << branchClass;
        if (!enclosingClasses.isEmpty()) {
            if (conditionalBranch(r.tag))
                branchClass = enclosingClasses.last();
            if (r.tag == "#endif") {
                branchClass = enclosingClasses.takeLast();
                if (enclosingClasses.isEmpty())
                    branchClass = activeClass;
            }
        }
        if (r.tag == "类" || r.tag == "程序集") {
            branchClass = r.tag == "类";
            if (!conditional || !symbols->excluded(file, i + 1))
                activeClass = branchClass;
        }
        if (r.tag == "子程序" && !r.columns.isEmpty()) {
            bool useClass = conditional && symbols->excluded(file, i + 1) ? branchClass : activeClass;
            if (useClass != (r.columns.size() == classMethodTitles.size())) {
                auto text = document.findBlockByNumber(i).text();
                auto l = splitLine(text, i + 1, file);
                r = tableRow(l, text, metrics, useClass);
                r.leading = leading(text);
                if (focusedRow == i)
                    result.resetColumn = true;
            }
        }
        if (r.hidden || r.marker) {
            r.number = 0;
            ++i;
            continue;
        }
        r.number = ++number;
        number += r.extraRows();
        if (r.columns.isEmpty()) {
            if (result.onlyTables && document.findBlockByNumber(i).length() > 1)
                result.onlyTables = false;
            ++i;
            continue;
        }
        const bool attached =
            i > 0 && !rows[i - 1].columns.isEmpty() && childTable(rows[i - 1].tag) == r.tag;
        r.headerGap = attached                                                ? 0
                      : (r.tag == "子程序" || r.dll() || r.tag == "数据类型") ? 8
                      : r.tag == "局部变量"                                   ? 4
                                                                              : 6;
        int j = i + 1;
        while (j < rows.size() && !rows[j].columns.isEmpty() && sameTable(r.tag, rows[j].tag))
            ++j;
        if (r.tag == "参数") {
            const bool dll = attached && rows[i - 1].dll();
            // Original DLL imports use 传址 and 数组. Keep the ECC
            // optional column visible when a declaration actually uses it.
            bool optional = !dll;
            for (int k = i; k < j && !optional; ++k)
                optional = rows[k].columns.size() == 6 && !rows[k].columns[3].value.isEmpty();
            for (int k = i; k < j; ++k) {
                auto &cols = rows[k].columns;
                if (optional != (cols.size() == 6)) {
                    if (optional) {
                        const auto text = document.findBlockByNumber(k).text();
                        cols = tableRow(splitLine(text, k + 1, file), text, metrics).columns;
                    } else
                        cols.removeAt(3);
                    if (focusedRow == k)
                        result.resetColumn = true;
                }
                cols[2].title = dll ? "传址" : "参考";
            }
        }
        // Start from unshared measurements so shortening any cell can
        // shrink the entire signature again, even on an incremental edit.
        for (auto &col : r.columns)
            col.width = col.naturalWidth;
        for (int n = i + 1; n < j; ++n) {
            auto &next = rows[n];
            next.number = ++number;
            next.headerGap = -1;
            for (int k = 0; k < r.columns.size(); ++k)
                r.columns[k].width = qMax(r.columns[k].width, next.columns[k].naturalWidth);
        }
        if (attached)
            joinSignature(rows[i - 1], r);
        result.longest = qMax(result.longest, 8 + fitDeclaration(r));
        for (int l = i + 1; l < j; ++l)
            for (int k = 0; k < r.columns.size(); ++k)
                rows[l].columns[k].width = r.columns[k].width;
        i = j;
    }
    return result;
}
} // namespace e::ide::table
