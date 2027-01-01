#pragma once
#include "completion.hpp"
#include <QFontMetrics>
#include <QTextDocument>

namespace e::ide::table {
// The table is a projection of real document blocks. There is a single
// cursor, selection, undo history and input method for the entire program.
struct Column {
    Str title, value;
    int field = 0, begin = 0, end = 0, naturalWidth = 0, width = 0;
    bool check = false, missing = false, longText = false, quoted = false;
};
struct Row {
    Str tag;
    QVector<Column> columns;
    int number = 0, depth = 0, finish = -1, leading = 0;
    int headerGap = -1; // -1 for data only, 0 for an attached parameter or member header.
    bool hidden = false, branch = false, ending = false, folded = false, plainEnd = false, marker = false,
         disabled = false;
    // Branches share their opener's rail. A conditional with alternatives
    // has a second rail joining the arms, while a loop closes on its own row.
    int parent = -1, firstJoin = -1, join = -1, otherwise = -1, lastBody = -1;
    // One DLL source block has three numbered data rows. Its last two
    // visual cells span the entire signature, each below its own caption.
    bool dll() const { return tag == "DLL命令" && columns.size() == 6; }
    int extraRows() const { return dll() ? 2 : 0; }
    int firstRowSize() const { return dll() ? 4 : columns.size(); }
    int subrow(int col) const { return dll() ? qMax(0, col - 3) : 0; }
    bool rightEdge(int col) const { return col >= firstRowSize() - 1; }
};

QColor header(const Str &tag);
bool conditionalStart(const Str &tag);
bool conditionalBranch(const Str &tag);
int leading(const Str &line);

Str flagName(const Str &name);
Str toggleFlag(const Line &line, const Str &title, int column);
bool declarationRow(const Str &text, Line &parsed);
Row tableRow(const Line &line, const Str &text, const QFontMetrics &metrics, bool classMethod = false);
bool hasParameters(const Str &tag);
Str childTable(const Str &tag);

struct TableMetrics {
    int longest = 0;
    bool onlyTables = true;
    bool resetColumn = false;
};

// Resolve the visual geometry and folding metadata without moving the
// document cursor or touching scroll bars, selections or the undo stack.
TableMetrics arrange(QVector<Row> &rows, const QTextDocument &document, const QFontMetrics &metrics,
                     const CompletionIndex *symbols, const Str &file, int focusedRow);
void assignScopes(QVector<Row> &rows, const CompletionIndex *symbols, const Str &file);
} // namespace e::ide::table
