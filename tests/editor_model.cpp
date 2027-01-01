#include "classic.hpp"
#include "editor/rows.hpp"
#include <cstdio>

using namespace e;
using namespace e::ide;

namespace {
int width(const table::Row &row) {
    int total = 0;
    for (int i = 0; i < row.firstRowSize(); ++i)
        total += row.columns.at(i).width;
    return total;
}

void signatures() {
    const QStringList lines{".子程序 计算, 整数型, 公开", ".参数 输入, 整数型",
                            ".参数 输出, 逻辑型, 参考",   ".数据类型 记录, 公开",
                            ".成员 内容, 文本型",         ".DLL命令 测试, 整数型, “sample.dll”, “Test”",
                            ".参数 参数值, 整数型"};
    QTextDocument document(lines.join('\n'));
    QFontMetrics metrics(QApplication::font());
    QVector<table::Row> rows;
    for (const auto &text : lines)
        rows << table::tableRow(splitLine(text, rows.size() + 1, {}), text, metrics);
    auto layout = [&] {
        return table::arrange(rows, document, metrics, nullptr, {}, 6);
    };
    const auto initial = layout();
    require(initial.onlyTables && initial.resetColumn, "DLL 参数首次隐藏空的可空列后必须重新命中单元格");
    require(rows.at(6).columns.size() == 5 && rows.at(6).columns.at(2).title == "传址",
            "DLL 参数表按引用传递");
    require(rows.at(6).number == 9 && rows.at(2).headerGap == -1, "多行声明与连续参数的可见行号");
    for (int parent : {0, 3, 5}) {
        const auto &child = rows.at(parent + 1);
        require(child.headerGap == 0 && width(rows.at(parent)) == width(child), "声明与子表共享边界");
    }
    require(!layout().resetColumn, "重复排版不得丢失当前单元格");
    const int old = rows.at(2).columns.at(0).naturalWidth;
    rows[2].columns[0].naturalWidth = initial.longest + 100;
    require(layout().longest > initial.longest && width(rows[0]) == width(rows[2]), "参数增宽应联动表头");
    rows[2].columns[0].naturalWidth = old;
    require(layout().longest == initial.longest, "参数缩短后应恢复原始宽度");
}

void scopes() {
    QVector<table::Row> rows;
    for (const auto *tag :
         {"子程序", "判断循环首", "#ifdef", "如果真", "#else", "", "#endif", "判断循环尾", "子程序", ""}) {
        table::Row row;
        row.tag = tag;
        rows.append(row);
    }
    table::assignScopes(rows, nullptr, {});
    require(rows[0].finish == 7 && rows[8].finish == 9, "子程序折叠应止于下一个声明之前");
    require(rows[2].finish == 6 && rows[1].finish == 7 && rows[7].parent == 1, "条件与循环折叠相互独立");
    require(rows[5].parent == 1 && rows[5].depth == 2, "其他分支中的未闭合语句不得改变缩进");
}

void document() {
    const Str input = ".版本 2\n.程序集 示例\n.子程序 计算\n返回 (1)\n";
    Editor editor("示例.ecc", input);
    auto *document = editor.textEdit()->document();
    editor.showSource(true);
    editor.selectRange(input.indexOf('1'), 1);
    editor.textEdit()->insertPlainText("2");
    editor.showSource(false);
    require(editor.textEdit()->document() == document && editor.source().contains("返回 (2)"),
            "两种视图保持同一文档");
    editor.undo();
    require(editor.source() == input, "切换视图后仍能撤销源码编辑");
}
} // namespace

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    try {
        signatures();
        scopes();
        document();
        return 0;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
}
