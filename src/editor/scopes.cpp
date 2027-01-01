#include "editor/rows.hpp"
#include "edit_language.hpp"

namespace e::ide::table {
void assignScopes(QVector<Row> &rows, const CompletionIndex *symbols, const Str &file) {
    QVector<int> stack;
    struct Conditional {
        int start;
        QVector<int> enclosing;
    };
    QVector<Conditional> groups;
    int activeMethod = -1, activeUnit = -1, skippedMethod = -1, skippedUnit = -1;
    auto close = [&](int &index, int end) {
        if (index >= 0)
            rows[index].finish = end;
        index = -1;
    };
    for (int i = 0; i < rows.size(); ++i) {
        auto &r = rows[i];
        r.finish = r.parent = -1;
        r.ending = r.branch = false;
        auto &tag = r.tag;
        if (!groups.isEmpty() && (conditionalBranch(tag) || tag == "#endif")) {
            const auto &group = groups.last();
            // Each alternative starts at the same indentation. An
            // unfinished statement in an inactive arm cannot move the
            // guides of the active one, or hide a sibling directive.
            for (auto ptr : {&activeMethod, &activeUnit, &skippedMethod, &skippedUnit})
                if (*ptr > group.start)
                    close(*ptr, i - 1);
            stack = group.enclosing;
            if (tag == "#endif")
                rows[groups.takeLast().start].finish = i;
        }
        bool startUnit = tag == "程序集" || tag == "类";
        bool methodStart = hasParameters(tag) || !lifecycleName(tag).isEmpty() || tag == "数据类型";
        if (startUnit || methodStart) {
            // A disabled declaration can fold its own body, but cannot
            // close a surrounding live class or method.
            bool skipped = symbols && symbols->excluded(file, i + 1);
            int &method = skipped ? skippedMethod : activeMethod;
            int &unit = skipped ? skippedUnit : activeUnit;
            auto before = [&](int start) {
                for (const auto &group : groups)
                    if (group.start > start)
                        return group.start - 1;
                return i - 1;
            };
            close(method, before(method));
            if (startUnit) {
                close(unit, before(unit));
                unit = i;
            }
            if (methodStart)
                method = i;
            stack.clear();
        }
        if (r.hidden)
            continue;
        bool tail = tag.endsWith("结束") || tag.endsWith("循环尾") || tag == "循环判断尾";
        if (!stack.isEmpty())
            r.parent = stack.last();
        r.branch = tag == "否则" || tag == "判断" || tag == "默认";
        if (tail && !stack.isEmpty() && EditLanguage::closing(rows[stack.last()].tag) == tag) {
            r.ending = true;
            rows[stack.takeLast()].finish = i;
        }
        r.depth =
            qMax(0, stack.size() - int(r.branch)) + qMax(0, groups.size() - int(conditionalBranch(tag)));
        if (conditionalStart(tag))
            groups.append(Conditional{i, stack});
        if (!EditLanguage::closing(tag).isEmpty())
            stack.append(i);
    }
    for (auto ptr : {&activeMethod, &activeUnit, &skippedMethod, &skippedUnit})
        close(*ptr, rows.size() - 1);
}
} // namespace e::ide::table
