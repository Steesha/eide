#include "classic.hpp"
#include <QTextBlock>

namespace e::ide {
namespace {
const QMap<Str,QStringList> columnNames{
    {"程序集",{"程序集名","基类","公开","备 注"}},
    {"类",{"类 名","基类","公开","备 注"}},
    {"子程序",{"子程序名","返回值类型","公开","易包","备 注"}},
    {"程序集变量",{"程序集变量名","类 型","静态","数 组","备 注"}},
    {"全局变量",{"全局变量名","类 型","公开","数 组","备 注"}},
    {"局部变量",{"局部变量名","类 型","静态","数 组","备 注"}},
    {"参数",{"参数名","类 型","参考","可空","数组","备 注"}},
    {"DLL命令",{"DLL命令名","返回值类型","DLL库文件名","在DLL库中对应命令名","公开","备 注"}},
    {"数据类型",{"数据类型名","公开","备 注"}},
    {"成员",{"成员名","类 型","参考","数 组","备 注"}},
    {"常量",{"常量名","常量值","公开","备 注"}},
    {"图片",{"图片名","资源文件","公开","备 注"}},
    {"声音",{"声音名","资源文件","公开","备 注"}}
};
QColor header(const Str &tag) {
    if(tag=="子程序") return QColor("#e6eee4");
    if(tag=="参数") return QColor("#e7edef");
    if(tag=="局部变量" || tag=="程序集变量") return QColor("#f1ebdf");
    return QColor("#eaeaea");
}
QStringList cells(Line l) {
    auto f=l.fields;
    while(f.size()<columnNames[l.directive].size()) f.append(Str{});
    if(l.directive=="子程序") {
        f[3]=f.value(2).contains("易包")?"易包":f[3];
        f[4]=l.fields.value(3);
        f[3]=f.value(2).contains("易包")?"易包":"";
        f[2]=f[2].contains("公开")?"公开":"";
    }
    if(l.directive=="参数") {
        f[5]=l.fields.value(3);
        auto flags=f[2];
        for(int j=2;j<5;++j) f[j]=flags.contains(columnNames[l.directive][j])?columnNames[l.directive][j]:Str{};
    }
    return f;
}
Str decl(Line l,QStringList values) {
    if(l.directive=="子程序" || l.directive=="参数") {
        int end=l.directive=="子程序"?4:5;
        QStringList attrs;
        for(int j=2;j<end;++j) if(!values[j].isEmpty()) attrs<<values[j];
        values=QStringList{values[0],values[1],attrs.join(" "),values[end]};
    }
    for(auto &s:values) {
        if((s.contains(',') || s.contains("，") || s.contains('\'')) && !s.startsWith('"') && !s.startsWith("“"))
            s=quote(s);
    }
    return declaration(l.directive,values)+(l.comment.isEmpty()?"":"  ' "+l.comment);
}
struct Part {int start,n;QColor color;};
QVector<Part> colors(const Str &s) {
    using K=TokenKind;
    auto tokens=Lexer(s).all();
    QVector<Part> result;
    K previous=K::End;
    for(int i=0;i<tokens.size();++i) {
        auto &t=tokens[i];
        QColor color;
        switch(t.kind) {
        case K::Directive: case K::Operator: case K::Boolean:
            color=QColor("#0000c8");break;
        case K::Text:case K::Date: color=QColor("#008989");break;
        case K::Comment:color=QColor("#008000");break;
        case K::Hash:case K::Ampersand:color=QColor("#ad0093");break;
        case K::Invalid:color=QColor("#cc0000");break;
        case K::Number:color=QColor("#9e0000");break;
        case K::Identifier:{
            int j=i+1;
            while(j<tokens.size() && tokens[j].kind==K::Space) ++j;
            if(previous==K::Hash || previous==K::Ampersand) color=QColor("#ad0093");
            else if(j<tokens.size() && tokens[j].kind==K::LeftParen) color=QColor("#0000c8");
            break;
        }
        default:break;
        }
        if(color.isValid()) result.append({t.offset,t.length,color});
        if(!t.trivia()) previous=t.kind;
    }
    return result;
}
class Highlight:public QSyntaxHighlighter {
public:
    explicit Highlight(QTextDocument *doc):QSyntaxHighlighter(doc){}
    void highlightBlock(const Str &line) override {
        for(auto &p:colors(line)) setFormat(p.start,p.n,p.color);
    }
};
}
class Editor::Sheet:public QAbstractScrollArea {
    struct Row {
        int index=0,y=0,num=0;
        Str text,tag;
        QStringList fields,titles;
        QVector<int> widths;
        int depth=0;
        bool head=false;
        bool table() const {return !titles.isEmpty();}
    };
    QVector<Row> rows;
    QPlainTextEdit *doc;
    QLineEdit *input;
    int selected=0,column=0,total=0,right=0;
    static constexpr int x0=84,h=21;
    int top() const {return verticalScrollBar()->value();}
    int left() const {return horizontalScrollBar()->value();}
    QRect cell(const Row &row,int col) const {
        int x=x0;
        int width=qMax(right,viewport()->width())-x0;
        if(row.table()) {
            for(int i=0;i<col;++i) x+=row.widths[i];
            width=row.widths[col];
        }
        return {x-left(),row.y-top(),width,h};
    }
    void ranges() {
        verticalScrollBar()->setPageStep(viewport()->height());
        verticalScrollBar()->setSingleStep(h);
        verticalScrollBar()->setRange(0,qMax(0,total-viewport()->height()));
        horizontalScrollBar()->setPageStep(viewport()->width());
        horizontalScrollBar()->setRange(0,qMax(0,right-viewport()->width()));
    }
    void showCell() {
        if(rows.isEmpty()) return;
        auto box=cell(rows[selected],column);
        if(box.top()<h) verticalScrollBar()->setValue(top()+box.top()-h);
        if(box.bottom()>viewport()->height()) verticalScrollBar()->setValue(top()+box.bottom()-viewport()->height()+4);
        if(box.left()<0) horizontalScrollBar()->setValue(left()+box.left());
        if(box.right()>viewport()->width() && box.width()<viewport()->width())
            horizontalScrollBar()->setValue(left()+box.right()-viewport()->width()+2);
    }
    void select(int r,int c,bool scroll=true) {
        if(rows.isEmpty()) return;
        selected=qBound(0,r,rows.size()-1);
        column=qBound(0,c,qMax(0,rows[selected].widths.size()-1));
        if(scroll) showCell();
        auto block=doc->document()->findBlockByNumber(rows[selected].index);
        if(block.isValid()) doc->setTextCursor(QTextCursor(block));
        viewport()->update();
    }
    void replace(const Str &s) {
        if(rows.isEmpty()) return;
        auto r=rows[selected];
        auto block=doc->document()->findBlockByNumber(r.index);
        if(!block.isValid() || s==block.text()) return;
        QTextCursor c(block);
        c.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
        c.insertText(s);
        doc->setTextCursor(c);
        refresh();
    }
    void edit(bool clear=false,Str initial={}) {
        if(rows.isEmpty() || input->isVisible()) return;
        auto &row=rows[selected];
        auto text=row.table()?row.fields.value(column):row.text;
        auto box=cell(row,column);
        box.setWidth(qMax(64,qMin(viewport()->width()-box.left(),qMax(box.width(),fontMetrics().horizontalAdvance(text)+12))));
        input->setGeometry(box);
        input->setText(clear?initial:text);
        input->show();
        input->setFocus();
        if(row.table() && !clear) input->selectAll();
    }
    void addLine() {
        if(rows.isEmpty()) return;
        auto row=rows[selected];
        int next=row.index+1;
        QTextCursor c(doc->document()->findBlockByNumber(row.index));
        c.movePosition(QTextCursor::EndOfBlock);
        c.insertBlock();
        doc->setTextCursor(c);
        refresh();
        go(next);
        edit();
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(viewport());
        auto bounds=viewport()->rect();
        p.fillRect(bounds,Qt::white);
        p.fillRect(0,0,20,bounds.height(),QColor("#ededed"));
        auto it=std::lower_bound(rows.cbegin(),rows.cend(),top()-h,[](const Row &r,int y){return r.y<y;});
        for(;it!=rows.cend();++it) {
            auto &row=*it;
            int y=row.y-top();
            if(y>bounds.height()+h) break;
            bool active=it-rows.cbegin()==selected;
            int x=x0-left();
            p.setPen(QColor("#0000c0"));
            p.drawText(QRect(21,y,35,h),Qt::AlignRight|Qt::AlignVCenter,Str::number(row.num));
            if(active) {
                p.drawLine(10,y+6,10,y+14);
                p.drawLine(7,y+11,10,y+14);p.drawLine(13,y+11,10,y+14);
                p.drawText(QRect(59,y,12,h),Qt::AlignCenter,"＋");
            }
            p.save();
            p.setClipRect(75,0,bounds.width(),bounds.height());
            if(row.table()) {
                for(int col=0;col<row.widths.size();++col) {
                    auto cellRect=cell(row,col);
                    if(row.head) {
                        auto title=cellRect.translated(0,-h);
                        p.setPen(QColor("#898989"));p.setBrush(header(row.tag));p.drawRect(title);
                        p.setPen(Qt::black);p.drawText(title.adjusted(5,0,-2,0),Qt::AlignVCenter,row.titles[col]);
                    }
                    p.setPen(QColor("#898989"));
                    p.setBrush(active && hasFocus() && column==col?QColor("#ffffda"):Qt::white);
                    p.drawRect(cellRect);
                    p.setPen(QColor(col==row.widths.size()-1?"#008000":"#0000b0"));
                    p.drawText(cellRect.adjusted(5,0,-2,0),Qt::AlignVCenter|Qt::TextSingleLine,
                        fontMetrics().elidedText(row.fields.value(col),Qt::ElideRight,cellRect.width()-8));
                }
            } else {
                if(active && hasFocus()) p.fillRect(x,y,bounds.width()-x,h,QColor("#ffffe3"));
                int base=x;
                if(row.depth>0) {
                    p.setPen(QColor("#4d6999"));
                    for(int i=0;i<row.depth;++i) p.drawLine(x+6+i*22,y,x+6+i*22,y+h);
                    base+=row.depth*22;
                }
                auto s=row.text.trimmed();
                int start=0;
                auto part=[&](int end,const QColor &color) {
                    auto chunk=s.mid(start,end-start);
                    p.setPen(color);
                    p.drawText(base,y+(h+fontMetrics().ascent()-fontMetrics().descent())/2,chunk);
                    base+=fontMetrics().horizontalAdvance(chunk);start=end;
                };
                for(auto &item:colors(s)) {
                    part(item.start,Qt::black);
                    part(item.start+item.n,item.color);
                }
                part(s.size(),Qt::black);
            }
            p.restore();
        }
    }
    void resizeEvent(QResizeEvent *e) override {QAbstractScrollArea::resizeEvent(e); ranges();}
    void scrollContentsBy(int,int) override {
        if(input->isVisible() && !rows.isEmpty()) input->move(cell(rows[selected],column).topLeft());
        viewport()->update();
    }
    void mousePressEvent(QMouseEvent *e) override {
        commit();
        int index=0;
        while(index<rows.size() && rows[index].y+h<=e->pos().y()+top()) ++index;
        int col=0;
        if(index<rows.size()) {
            auto &r=rows[index];
            while(col<r.widths.size()-1 && cell(r,col).right()<e->pos().x()) ++col;
        }
        select(index,col,false);
        setFocus();
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {mousePressEvent(e);edit();}
    void keyPressEvent(QKeyEvent *e) override {
        if(e->matches(QKeySequence::Copy) && !rows.isEmpty()) {
            QApplication::clipboard()->setText(rows[selected].text);return;
        }
        if(e->matches(QKeySequence::Paste)) {edit(true,QApplication::clipboard()->text());return;}
        if(e->matches(QKeySequence::Undo)) {doc->undo();refresh();return;}
        if(e->matches(QKeySequence::Redo)) {doc->redo();refresh();return;}
        switch(e->key()) {
        case Qt::Key_Down: select(selected+1,column);break;
        case Qt::Key_Up: select(selected-1,column);break;
        case Qt::Key_Right: select(selected,column+1);break;
        case Qt::Key_Left: select(selected,column-1);break;
        case Qt::Key_Insert: addLine();break;
        case Qt::Key_Return:case Qt::Key_Enter:case Qt::Key_F2:edit();break;
        case Qt::Key_Delete:case Qt::Key_Backspace:edit(true);break;
        default:
            if(!e->text().isEmpty() && e->text()[0].isPrint()) edit(true,e->text());
            else QAbstractScrollArea::keyPressEvent(e);
        }
    }
    bool eventFilter(QObject *o,QEvent *e) override {
        if(o==input && e->type()==QEvent::KeyPress) {
            auto k=static_cast<QKeyEvent*>(e)->key();
            if(k==Qt::Key_Escape) {input->hide();setFocus();return true;}
            if(k==Qt::Key_Return || k==Qt::Key_Enter || k==Qt::Key_Tab || k==Qt::Key_Backtab) {
                commit();setFocus();
                if(rows.isEmpty()) return true;
                if(k==Qt::Key_Tab || k==Qt::Key_Backtab) {
                    if(k==Qt::Key_Tab && column+1>=rows[selected].widths.size()) select(selected+1,0);
                    else select(selected,column+(k==Qt::Key_Tab?1:-1));
                    edit();
                } else if(!rows[selected].table()) addLine();
                else select(selected+1,0);
                return true;
            }
        }
        if(o==input && e->type()==QEvent::FocusOut) commit();
        return QAbstractScrollArea::eventFilter(o,e);
    }
public:
    explicit Sheet(QPlainTextEdit *document):doc(document) {
        setFocusPolicy(Qt::StrongFocus);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        input=new QLineEdit(viewport());
        input->setObjectName("field");
        input->hide();
        input->installEventFilter(this);
        refresh();
    }
    void commit() {
        if(input->isHidden() || rows.isEmpty()) return;
        auto s=input->text();
        input->hide();
        auto row=rows[selected];
        if(row.table()) {
            try {
                auto l=splitLine(row.text,row.index+1,{});
                row.fields[column]=s;
                s=decl(l,row.fields);
            } catch(const Error &) {return;}
        }
        replace(s);
    }
    void transfer(int op) {
        commit();
        if(rows.isEmpty()) return;
        if(op==2) {
            auto s=QApplication::clipboard()->text();
            replace(s);
        } else {
            QApplication::clipboard()->setText(rows[selected].text);
            if(op==0) replace({});
        }
    }
    void go(int line) {
        for(int i=0;i<rows.size();++i) if(rows[i].index>=line) {select(i,0);return;}
    }
    void refresh() {
        rows.clear();
        int y=5,number=0,depth=0;
        right=300;
        Str prev;
        auto block=doc->document()->firstBlock();
        while(block.isValid()) {
            Row row;
            row.index=block.blockNumber();row.text=block.text();
            block=block.next();
            Line l;
            try {l=splitLine(row.text,row.index+1,{});}
            catch(const Error &) {}
            if(l.directive=="版本" || l.directive=="支持库") continue;
            row.num=++number;
            row.tag=l.directive;
            row.titles=columnNames.value(row.tag);
            if(row.table()) {
                row.head=prev!=row.tag || row.tag=="子程序";
                row.fields=cells(l);
                if(row.head) y+=h+(rows.isEmpty()?0:8);
                if(row.tag=="程序集" && row.fields.value(1).isEmpty() && row.fields.value(2).isEmpty())
                    row.titles=QStringList{row.fields.value(0).contains("窗口")?"窗口程序集名":"程序集名","保  留","保 留","备 注"};
                for(int col=0;col<row.titles.size();++col) {
                    int w=qMax(fontMetrics().horizontalAdvance(row.titles[col]),
                               fontMetrics().horizontalAdvance(row.fields.value(col)))+11;
                    if(col==row.titles.size()-1 && row.tag=="子程序") w=qMax(78,w);
                    if(row.tag=="程序集" && col==1) w=qMax(54,w);
                    row.widths<<qBound(37,w,col==row.titles.size()-1?480:330);
                }
                depth=0;
            } else {
                auto tag=row.tag;
                bool branch=tag=="否则" || tag=="判断" || tag=="默认";
                if(branch || tag.endsWith("结束") || tag.endsWith("循环尾") || tag=="循环判断尾") depth=qMax(0,depth-1);
                row.depth=depth;
                if(branch || tag=="如果" || tag=="如果真" || tag=="判断开始" || tag.endsWith("循环首") || tag=="循环判断首") ++depth;
                right=qMax(right,x0+depth*22+fontMetrics().horizontalAdvance(row.text)+48);
            }
            row.y=y;y+=h;
            prev=row.tag;
            rows.append(row);
        }
        for(int i=0;i<rows.size();) {
            if(!rows[i].table()) {++i;continue;}
            int end=i+1;
            auto widths=rows[i].widths;
            while(end<rows.size() && rows[end].table() && !rows[end].head) {
                for(int k=0;k<widths.size();++k) widths[k]=qMax(widths[k],rows[end].widths.value(k));
                ++end;
            }
            int w=x0+8; for(auto n:widths) w+=n;
            right=qMax(right,w);
            while(i<end) rows[i++].widths=widths;
        }
        total=y+56;
        ranges();
        select(selected,column,false);
        viewport()->update();
    }
};
Editor::Editor(const Str &path,const Str &text):file(path) {
    plain=new QPlainTextEdit(text);
    plain->setLineWrapMode(QPlainTextEdit::NoWrap);
    plain->setTabStopDistance(plain->fontMetrics().horizontalAdvance("    "));
    plain->setObjectName("source");
    new Highlight(plain->document());
    sheet=new Sheet(plain);
    addWidget(sheet);addWidget(plain);
    setCurrentWidget(sheet);
}
void Editor::showSource(bool enabled) {
    commit();
    if(!enabled) {
        int line=plain->textCursor().blockNumber();
        sheet->refresh();sheet->go(line);
    }
    setCurrentWidget(enabled?static_cast<QWidget*>(plain):sheet);
    currentWidget()->setFocus();
}
Str Editor::source() const {return plain->toPlainText();}
void Editor::commit() {sheet->commit();}
void Editor::go(int line) {
    commit();
    auto block=plain->document()->findBlockByNumber(qMax(0,line-1));
    if(block.isValid()) {
        plain->setTextCursor(QTextCursor(block));
        plain->centerCursor();
        if(currentWidget()==sheet) sheet->go(line-1);
    }
}
void Editor::insertText(const Str &s) {
    commit();
    auto c=plain->textCursor();c.movePosition(QTextCursor::EndOfBlock);
    if(c.block().text().trimmed().size()) c.insertBlock();
    c.insertText(s);
    plain->setTextCursor(c);
    sheet->refresh();
    go(c.blockNumber()+1);
}
void Editor::appendText(const Str &s) {
    commit();
    auto cursor=plain->textCursor();
    cursor.movePosition(QTextCursor::End);
    plain->setTextCursor(cursor);
    insertText(s);
}
void Editor::selectMethod(const Str &name) {
    commit();
    auto lines=source().split('\n');
    for(int i=0;i<lines.size();++i) {
        auto l=splitLine(lines[i],i+1,file);
        if(l.directive=="子程序" && l.fields.value(0)==name) {go(i+1);return;}
    }
    appendText(".子程序 "+name+"\n");
}
void Editor::undo() {commit();plain->undo();sheet->refresh();}
void Editor::redo() {commit();plain->redo();sheet->refresh();}
void Editor::transfer(int op) {
    if(currentWidget()==sheet) sheet->transfer(op);
    else if(!op) plain->cut();
    else if(op==1) plain->copy();
    else plain->paste();
}
bool Editor::search(const Str &text) {
    showSource(true);
    if(plain->find(text)) return true;
    plain->moveCursor(QTextCursor::Start);
    return plain->find(text);
}
} // namespace e::ide
