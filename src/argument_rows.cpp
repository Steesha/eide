#include "argument_rows.hpp"

namespace e::ide {
int BlockView::after(int at) const {
    if (at < 0)
        return rows.size();
    int i = at + 1;
    while (i < rows.size() && rows.at(i).depth > rows.at(at).depth)
        ++i;
    return i;
}
void BlockView::collapse(int at) {
    if (!open(at))
        return;
    int stop = after(at), count = stop - at - 1;
    rows.remove(at + 1, count);
    for (int i = at + 1; i < rows.size(); ++i)
        if (rows[i].parent >= stop)
            rows[i].parent -= count;
    if (rows.isEmpty()) {
        observed.clear();
        history.clear();
        top = 0;
    }
}
bool BlockView::expand(int at, const Str &text, const EditLanguage &language) {
    if (at >= rows.size() || at < -1 || open(at))
        return false;
    int depth = at < 0 ? 1 : rows[at].depth + 1;
    if (depth > 128)
        return false;
    int offset = at < 0 ? 0 : rows[at].begin;
    auto code = at < 0 ? text : text.mid(offset, rows[at].end - offset);
    auto args = language.arguments(code, at < 0);
    if (args.isEmpty())
        return false;
    observed = text;
    rows.insert(at + 1, args.size(), ArgumentRow{});
    for (int i = 0; i < args.size(); ++i) {
        auto &item = rows[at + 1 + i];
        static_cast<Argument &>(item) = args[i];
        item.begin += offset;
        item.end += offset;
        item.depth = depth;
        item.parent = at;
        item.last = i + 1 == args.size();
    }
    for (int i = at + 1 + args.size(); i < rows.size(); ++i)
        if (rows[i].parent > at)
            rows[i].parent += args.size();
    return true;
}
void BlockView::remember() {
    if (rows.size() > 1024 || observed.size() > 65536)
        return;
    if (!history.isEmpty() && history.last().text == observed)
        return;
    if (history.size() == 16)
        history.removeFirst();
    history.append({observed, rows});
}
bool BlockView::splice(int active, int action, Edit &edit) {
    if (active < 0 || active >= rows.size())
        return false;
    auto slot = rows.at(active);
    if (slot.separator.isEmpty() || !slot.prefix.isEmpty())
        return false;
    int parent = slot.parent;
    int start = action > 0 ? after(active) : active;
    int stop = action ? start : after(active);
    if (!action) {
        int count = 0, prev = -1;
        for (int i = parent + 1; i < rows.size() && rows[i].depth >= slot.depth; i = after(i)) {
            ++count;
            if (i < active)
                prev = i;
        }
        if (count <= slot.minimum)
            return false;
        if (!slot.last && stop < rows.size()) {
            edit.begin = slot.begin;
            edit.end = rows.at(stop).begin;
            edit.select = start;
        } else {
            if (prev < 0)
                return false;
            edit.begin = rows.at(prev).end;
            edit.end = slot.end;
            edit.select = prev;
        }
    } else {
        edit.begin = edit.end = action > 0 ? slot.end : slot.begin;
        edit.insert = slot.separator;
        edit.select = start;
    }
    if (edit.begin < 0 || edit.end < edit.begin || edit.end > observed.size())
        return false;
    // A newly inserted operand is temporarily an incomplete expression.
    // Adjust all affected spans before notifying the text document.
    remember();
    int delta = edit.insert.size() - (edit.end - edit.begin);
    int moved = action ? 1 : start - stop;
    for (int i = parent; i >= 0; i = rows.at(i).parent)
        rows[i].end += delta;
    for (int i = stop; i < rows.size(); ++i) {
        auto &row = rows[i];
        row.begin += delta;
        row.end += delta;
        if (row.parent >= stop)
            row.parent += moved;
    }
    if (!action) {
        rows.remove(start, stop - start);
        if (slot.last)
            rows[edit.select].last = true;
    } else {
        slot.begin = slot.end = edit.begin + (action > 0 ? delta : 0);
        if (action > 0)
            rows[active].last = false;
        else
            slot.last = false;
        rows.insert(start, slot);
    }
    observed.replace(edit.begin, edit.end - edit.begin, edit.insert);
    remember();
    return true;
}
bool BlockView::update(int active, const Str &text, bool restoring) {
    if (rows.isEmpty() || observed == text)
        return true;
    if (restoring) {
        for (int i = history.size() - 1; i >= 0; --i)
            if (history[i].text == text) {
                rows = history[i].rows;
                observed = text;
                return true;
            }
    }
    // An incomplete string, parenthesis or identifier is legal during editing.
    // Track the enclosing spans until the user leaves this field. Parsing the
    // whole expression here would destroy the fields on the very first quote.
    if (active >= 0 && active < rows.size()) {
        auto &old = rows[active];
        int delta = text.size() - observed.size();
        if (old.end + delta >= old.begin && text.leftRef(old.begin) == observed.leftRef(old.begin) &&
            text.midRef(old.end + delta) == observed.midRef(old.end)) {
            collapse(active);
            auto &field = rows[active];
            if (!field.prefix.isEmpty() && text.midRef(field.begin, field.prefix.size()) == field.prefix) {
                int added = field.prefix.size();
                for (int i = active - 1;
                     i >= 0 && rows[i].parent == field.parent && !rows[i].prefix.isEmpty(); --i) {
                    rows[i].begin += rows[i].prefix.size();
                    rows[i].end = rows[i].begin;
                    rows[i].prefix.clear();
                }
                field.begin += added;
                field.prefix.clear();
            }
            for (int i = active; i >= 0; i = rows[i].parent)
                rows[i].end += delta;
            int skipped = 0;
            for (int i = active + 1; i < rows.size(); ++i) {
                auto &s = rows[i];
                s.begin += delta;
                s.end += delta;
                if (s.parent == field.parent && !s.prefix.isEmpty())
                    s.prefix = Str(", ").repeated(++skipped);
            }
            observed = text;
            return true;
        }
    }
    collapse(-1);
    return false;
}
} // namespace e::ide
