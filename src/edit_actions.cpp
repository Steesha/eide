#include "classic.hpp"
#include "edit_language.hpp"

namespace e::ide {
namespace {
Str tag(const Str &text) {
    auto t = Lexer(text.trimmed()).next();
    if (t.kind != TokenKind::Directive)
        return {};
    if (t.spelling == ".禁用")
        t = Lexer(text.trimmed().mid(3).trimmed()).next();
    return t.kind == TokenKind::Directive ? t.spelling.mid(1) : Str{};
}
bool isMethod(const Str &name) {
    return !lifecycleName(name).isEmpty() || name == "子程序" || name == "DLL命令" || name == "外部命令";
}
bool isUnit(const Str &name) {
    return name == "程序集" || name == "类";
}
bool isHead(const Str &kind) {
    return isMethod(kind) || isUnit(kind) || kind == "数据类型";
}
Str indent(const Str &s) {
    int count = 0;
    while (count < s.size() && s[count].isSpace())
        ++count;
    return s.left(count);
}
Str unindent(const Str &s) {
    if (s.startsWith('\t'))
        return s.mid(1);
    return s.mid(qMin(4, indent(s).size()));
}
struct Segment {
    int first = -1, last = -1;
    QVector<int> branches;
};
Segment enclosure(QTextDocument *doc, int index, const Str &wanted = {}) {
    QVector<Segment> stack;
    int start = index;
    while (start > 0 && !isHead(tag(doc->findBlockByNumber(start).text())))
        --start;
    Segment result;
    for (auto b = doc->findBlockByNumber(start); b.isValid(); b = b.next()) {
        int i = b.blockNumber();
        auto name = tag(b.text());
        if (i > start && isHead(name))
            break;
        if (!EditLanguage::closing(name).isEmpty())
            stack.append({i, -1, {}});
        else if (!stack.isEmpty()) {
            if (name == "否则" || name == "判断" || name == "默认")
                stack.last().branches.append(i);
            if (name.endsWith("结束") || name.endsWith("尾")) {
                Segment s = stack.takeLast();
                s.last = i;
                auto head = tag(doc->findBlockByNumber(s.first).text());
                if (s.first <= index && i >= index && name == EditLanguage::closing(head) &&
                    (wanted.isEmpty() || wanted == head))
                    return s;
            }
        }
    }
    return result;
}
Str parameters(const Str &name) {
    if (name == "计次循环首")
        return " (, )";
    if (name == "变量循环首")
        return " (1, , 1, )";
    return " ()";
}
} // namespace

void Editor::wrap(const Str &kind, bool convert) {
    if (EditLanguage::closing(kind).isEmpty() || textEdit()->isReadOnly())
        return;
    commit();
    editRows(InsertLine, kind, convert);
}
void Editor::editRows(Action action, const Str &wrap, bool convert) {
    auto editor = textEdit();
    if (editor->isReadOnly())
        return;
    auto doc = editor->document();
    auto cursor = editor->textCursor();
    auto block = [&](int i) {
        return doc->findBlockByNumber(i);
    };
    auto kind = [&](int i) {
        return tag(block(i).text());
    };
    int first = doc->findBlock(cursor.selectionStart()).blockNumber();
    int last = doc->findBlock(cursor.selectionEnd() - int(cursor.hasSelection())).blockNumber();
    auto reject = [&](const Str &s) {
        if (describe)
            describe(s);
    };
    auto replace = [&](int start, int end, const Str &value, int offset = 0) {
        QTextCursor c(doc);
        c.setPosition(start);
        c.setPosition(end, QTextCursor::KeepAnchor);
        c.beginEditBlock();
        c.insertText(value);
        c.endEditBlock();
        c.setPosition(qBound(0, start + offset, doc->characterCount() - 1));
        editor->setTextCursor(c);
        editor->ensureCursorVisible();
    };
    auto insert = [&](int line, const Str &value) {
        bool append = line >= doc->blockCount();
        int point = append ? doc->characterCount() - 1 : block(line).position();
        replace(point, point, append ? "\n" + value : value + "\n");
        go(line + 1);
    };
    auto endOf = [&](int i) {
        return block(i).position() + block(i).length() - 1;
    };
    auto current = kind(first);
    auto begin = block(first);
    if (!wrap.isEmpty()) {
        auto prefix = indent(begin.text());
        QStringList body;
        Str condition, tailCondition;
        bool branch = wrap == "如果" || wrap == "判断开始";
        QStringList otherwise;
        if (convert) {
            auto scope = enclosure(doc, first);
            if (scope.first < 0)
                return reject("请将光标移至要转换的流程语句。");
            first = scope.first;
            last = scope.last;
            auto old = kind(first);
            if (wrap == old)
                return;
            if (scope.branches.size() > 1 ||
                (!branch && !scope.branches.isEmpty() && scope.branches.first() + 1 < last &&
                 !block(scope.branches.first() + 1).text().trimmed().isEmpty()))
                return reject("转换会丢失分支，请先整理分支内的语句。");
            prefix = indent(block(first).text());
            auto expressionOf = [&](int n) {
                auto s = block(n).text();
                int p = s.indexOf('(');
                return p >= 0 ? s.mid(p) : Str("()");
            };
            auto oldCondition = expressionOf(old == "循环判断首" ? last : first);
            if (old == "计次循环首" || old == "变量循环首" || wrap == "变量循环首" ||
                wrap == "计次循环首") {
                if (!oldCondition.remove(' ').remove(',').remove('(').remove(')').isEmpty())
                    return reject("循环参数无法直接转换，请先处理原来的参数。");
            } else if (wrap == "循环判断首")
                tailCondition = " " + oldCondition;
            else
                condition = " " + oldCondition;
            for (int i = first + 1; i < last; ++i) {
                if (scope.branches.contains(i))
                    continue;
                if (!scope.branches.isEmpty() && i > scope.branches.first()) {
                    if (!branch && !block(i).text().trimmed().isEmpty())
                        return reject("请先移出其他分支中的语句。");
                    otherwise << block(i).text();
                } else
                    body << block(i).text();
            }
        } else {
            int level = 0;
            for (int i = first; i <= last; ++i) {
                auto k = kind(i);
                if (isHead(k) || (!k.isEmpty() && !EditLanguage::flow(k) && k != "草稿"))
                    return reject("请选择子程序中的语句。");
                if (!EditLanguage::closing(k).isEmpty())
                    ++level;
                else if (k.endsWith("结束") || k.endsWith("尾"))
                    --level;
                if (level < 0 || (level == 0 && (k == "否则" || k == "判断" || k == "默认")))
                    return reject("请选择完整的流程语句。");
                body << "    " + block(i).text();
            }
            if (level)
                return reject("选择中有未结束的流程语句。");
        }
        if (condition.isEmpty())
            condition = parameters(wrap);
        Str top = prefix + "." + wrap + condition;
        if (body.isEmpty())
            body << prefix + "    ";
        if (branch) {
            body << prefix + (wrap == "如果" ? ".否则" : ".默认");
            if (otherwise.isEmpty())
                otherwise << prefix + "    ";
            body.append(otherwise);
        }
        auto closing = EditLanguage::closing(wrap);
        if (closing.endsWith("尾") && tailCondition.isEmpty())
            tailCondition = " ()";
        body << prefix + "." + closing + tailCondition;
        replace(block(first).position(), endOf(last), top + "\n" + body.join('\n'), top.indexOf('(') + 1);
        return;
    }
    if (action == InsertCase) {
        auto scope = enclosure(doc, first, "判断开始");
        if (scope.first < 0)
            return reject("请在判断语句内插入分支。");
        int pos = scope.last;
        for (int n : scope.branches)
            if (n > first || kind(n) == "默认") {
                pos = n;
                break;
            }
        auto space = indent(block(scope.first).text());
        insert(pos, space + ".判断 ()\n" + space + "    ");
        return;
    }
    if (action == InsertLine) {
        if (currentIndex() == 0 && !current.isEmpty() && !EditLanguage::flow(current) &&
            current != "草稿") {
            if (current == "参数" || current == "局部变量" || current == "全局变量" || current == "成员" ||
                current == "程序集变量" || current == "类变量" || current == "常量")
                insert(first, "." + current + " ");
            else
                return reject("在声明表格中按回车插入下一项。");
        } else
            insert(first, indent(begin.text()));
        return;
    }
    if (action == Mask || action == Unmask) {
        QTextCursor c(doc);
        c.beginEditBlock();
        for (int i = last; i >= first; --i) {
            auto b = block(i);
            Str line = b.text();
            int skip = indent(line).size();
            auto name = kind(i);
            if ((!name.isEmpty() && !EditLanguage::flow(name) && name != "草稿") || name == "默认" ||
                name == "否则" || name.endsWith("结束") || skip == line.size() || line.at(skip) == '\'')
                continue;
            c.setPosition(b.position() + skip);
            bool masked = line.midRef(skip, 4) == ".禁用 ";
            if (action == Mask && !masked)
                c.insertText(".禁用 ");
            if (action == Unmask && masked) {
                c.setPosition(c.position() + 4, QTextCursor::KeepAnchor);
                c.removeSelectedText();
            }
        }
        c.endEditBlock();
        return;
    }
    if (action == DeleteLine) {
        if (first == last && currentIndex() == 0) {
            if (isHead(current) && begin.next().isValid() && !isHead(kind(first + 1))) {
                int end = first + 1;
                while (end < doc->blockCount() && !isHead(kind(end)))
                    ++end;
                if (!cursor.hasSelection() || cursor.selectionEnd() < endOf(end - 1)) {
                    selectRange(begin.position(), endOf(end - 1) - begin.position());
                    return reject("已选中当前声明及其内容，再按删除行可删除选中部分。");
                }
            }
            if (EditLanguage::flow(current)) {
                auto scope = enclosure(doc, first);
                if (scope.first >= 0 && (scope.first == first || scope.last == first)) {
                    QStringList contents;
                    for (int i = scope.first + 1; i < scope.last; ++i)
                        if (!scope.branches.contains(i))
                            contents << unindent(block(i).text());
                    replace(block(scope.first).position(), endOf(scope.last), contents.join('\n'));
                    return;
                }
            }
        }
        int start = begin.position(), end = endOf(last);
        if (end + 1 < doc->characterCount())
            ++end;
        else if (start)
            --start;
        replace(start, end, {});
        go(first + 1);
        return;
    }
    if (action == InsertGlobal) {
        int i = 0;
        while (i < doc->blockCount() && QStringList{"版本", "支持库", "全局变量"}.contains(kind(i)))
            ++i;
        insert(i, ".全局变量 ");
        return;
    }
    int head = first;
    while (head > 0 && !isHead(kind(head)))
        --head;
    if (action == InsertUnit) {
        if (!isHead(kind(head)))
            return reject("请先插入程序集。");
        int i = head + 1, k = 1;
        while (i < doc->blockCount() && !isHead(kind(i)))
            ++i;
        auto s = source();
        while (s.contains(".子程序 子程序" + Str::number(k)))
            ++k;
        insert(i, ".子程序 子程序" + Str::number(k) + "\n");
        return;
    }
    if (action == InsertMember) {
        while (head > 0 && !isUnit(kind(head)))
            --head;
        if (!isUnit(kind(head)))
            return reject("请在程序集内插入变量。");
        int i = head + 1;
        while (i < doc->blockCount() && (kind(i) == "类变量" || kind(i) == "程序集变量"))
            ++i;
        insert(i, kind(head) == "类" ? ".类变量 " : ".程序集变量 ");
        return;
    }
    auto lifecycle = !lifecycleName(kind(head)).isEmpty();
    if (!isMethod(kind(head)) || (action == InsertLocal && kind(head) != "子程序" && !lifecycle))
        return reject("请先选择子程序。");
    if (lifecycle && action == InsertParameter)
        return reject("构造和析构方法不能声明参数。");
    int i = head + 1;
    while (i < doc->blockCount() && (kind(i) == "参数" || (action == InsertLocal && kind(i) == "局部变量")))
        ++i;
    insert(i, action == InsertLocal ? ".局部变量 " : ".参数 ");
}
} // namespace e::ide
