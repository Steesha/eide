#pragma once
#include "edit_language.hpp"
#include <QTextBlock>

namespace e::ide {
// Visual rows are ranges in one real text block. The document, including its
// selection, undo stack and input method, never contains the parameter labels.
struct ArgumentRow : Argument {
    int depth = 0;
    int parent = -1;
    bool last = false;
};
struct BlockView final : QTextBlockUserData {
    bool folded = false;
    QVector<ArgumentRow> rows;
    Str observed;
    int top = 0;
    struct Snapshot {
        Str text;
        QVector<ArgumentRow> rows;
    };
    QVector<Snapshot> history;

    static BlockView *get(const QTextBlock &block) { return static_cast<BlockView *>(block.userData()); }
    static BlockView &ensure(QTextBlock block) {
        if (!get(block))
            block.setUserData(new BlockView);
        return *get(block);
    }
    int after(int at) const;
    bool open(int at) const { return at >= -1 && at < rows.size() && after(at) > at + 1; }
    void collapse(int at);
    bool expand(int at, const Str &text, const EditLanguage &language);
    bool update(int active, const Str &text, bool restoring = false);
    // -1 inserts before, +1 inserts after, 0 deletes a variadic argument.
    struct Edit {
        int begin = 0, end = 0, select = -1;
        Str insert;
    };
    bool splice(int active, int action, Edit &edit);

private:
    void remember();
};
} // namespace e::ide
