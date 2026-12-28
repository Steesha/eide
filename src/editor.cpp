#include "classic.hpp"
#include <QTextBlock>

namespace e::ide {
namespace {
const QMap<Str,QStringList> columnNames{
    {"程序集",{"程序集名","基类","公开","备 注"}},
    {"类变量",{"类变量名","类 型","静态","数 组","备 注"}},
    {"类",{"类 名","基类","公开","备 注"}},
    {"子程序",{"子程序名","返回值类型","公开","易包","备 注"}},
    {"程序集变量",{"程序集变量名","类 型","静态","数 组","备 注"}},
    {"全局变量",{"全局变量名","类 型","公开","数 组","备 注"}},
    {"局部变量",{"局部变量名","类 型","静态","数 组","备 注"}},
    {"参数",{"参数名","类 型","参考","可空","数组","备 注"}},
    {"DLL命令",{"DLL命令名","返回值类型","DLL库文件名","在DLL库中对应命令名","公开","备 注"}},
    {"外部命令",{"外部命令名","返回值类型","动态库文件名","入口名","平台","公开","备 注"}},
    {"数据类型",{"数据类型名","公开","备 注"}},
    {"成员",{"成员名","类 型","参考","数 组","备 注"}},
    {"常量",{"常量名","常量值","公开","备 注"}},
    {"图片",{"图片名","资源文件","公开","备 注"}},
    {"声音",{"声音名","资源文件","公开","备 注"}}
};
QColor header(const Str &tag) {
    if(tag=="子程序") return QColor("#e6eee4");
    if(tag=="参数") return QColor("#e7edef");
    if(tag=="局部变量" || tag=="程序集变量") return QColor("#dbe5ef");
    return QColor("#eaeaea");
}
QStringList cells(Line l) {
    auto f=l.fields;
    while(f.size()<columnNames[l.directive].size()) f.append(Str{});
    if(l.directive=="子程序") {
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
QVector<Part> colors(const Str &s,const CompletionIndex *symbols) {
    using K=TokenKind;
    auto tokens=Lexer(s).all();
    QVector<Part> result;
    K previous=K::End;
    for(int i=0;i<tokens.size();++i) {
        auto &t=tokens[i];
        QColor color;
        switch(t.kind) {
        case K::LeftParen: case K::RightParen: case K::Comma: case K::LeftBracket: case K::RightBracket:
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
            else if(j<tokens.size() && tokens[j].kind==K::LeftParen)
                color=symbols && symbols->isCommand(t.spelling)?QColor("#b00000"):QColor("#0000c8");
            break;
        }
        default:break;
        }
        if(color.isValid()) result.append({t.offset,t.length,color});
        if(!t.trivia()) previous=t.kind;
    }
    return result;
}
// The table is a projection of real document blocks. There is a single
// cursor, selection, undo history and input method for the entire program.
struct Column {
    Str title,value;
    int begin=0,end=0,width=0;
    bool check=false,missing=false;
};
struct Row {
    Str tag;
    QVector<Column> columns;
    int number=0,depth=0,finish=-1;
    bool head=false,hidden=false,branch=false,ending=false,folded=false,plainEnd=false;
};
bool declarationRow(const Str &text,Line &l) {
    if(!text.trimmed().startsWith('.') && !text.trimmed().startsWith("．")) return false;
    try {l=splitLine(text,1,{});} catch(const Error &) {return false;}
    return columnNames.contains(l.directive);
}
bool sameTable(const Str &a,const Str &b) {
    return a==b && a!="子程序" && a!="DLL命令" && a!="外部命令" && a!="数据类型" && a!="程序集" && a!="类";
}
Row tableRow(const Line &l,const Str &text,const QFontMetrics &metrics) {
    Row row;
    row.tag=l.directive;
    auto titles=columnNames.value(row.tag);
    auto values=cells(l);
    if(row.tag=="程序集" && values[1].isEmpty() && values[2].isEmpty())
        titles=QStringList{values[0].contains("窗口")?"窗口程序集名":"程序集名","保  留","保 留","备 注"};
    if(row.tag=="局部变量") titles[0]="变量名";
    int end=text.size(),begin=0;
    QVector<QPair<int,int>> fields;
    auto append=[&](int stop) {
        while(begin<stop && text.at(begin).isSpace()) ++begin;
        while(stop>begin && text.at(stop-1).isSpace()) --stop;
        fields.append({begin,stop});
    };
    for(auto &t:l.tokens) {
        if(t.kind==TokenKind::Directive) begin=t.column-1+t.length;
        if(t.kind==TokenKind::Comma) {append(t.column-1);begin=t.column-1+t.length;}
        if(t.kind==TokenKind::Comment) {end=t.column-1;break;}
    }
    append(end);
    for(int i=0;i<titles.size();++i) {
        int slot=i;
        if(row.tag=="子程序" && i>=3) slot=i-1;
        if(row.tag=="参数" && i>=3) slot=i==5?3:2;
        Column col;
        col.title=titles[i];col.value=values.value(i);
        col.check=QStringList{"公开","易包","参考","可空","静态","数组"}.contains(col.title);
        col.missing=slot>=fields.size();
        auto span=fields.value(slot,{end,end});
        col.begin=span.first;col.end=span.second;
        col.width=qMax(metrics.horizontalAdvance(col.title),metrics.horizontalAdvance(col.value))+12;
        if(i==titles.size()-1 && row.tag=="子程序") col.width=qMax(76,col.width);
        if(row.tag=="程序集" && i==1) col.width=qMax(54,col.width);
        col.width=qMax(36,col.width);
        row.columns.append(col);
    }
    return row;
}
class Highlight final: public QSyntaxHighlighter {
    QFont normal;
    int height;
    const CompletionIndex *symbols;
public:
    bool source=false;
    Highlight(QTextDocument *d,QFont f,int h,const CompletionIndex *index):QSyntaxHighlighter(d),normal(f),height(h),symbols(index){}
    void highlightBlock(const Str &text) override {
        Line l;
        if(!source && declarationRow(text,l)) {
            Line prev;
            auto before=currentBlock().previous();
            bool head=!before.isValid() || !declarationRow(before.text(),prev) || !sameTable(prev.directive,l.directive);
            QFont font=normal;
            int target=head?height*2+6:height;
            int pixel=qMax(10,target*normal.pixelSize()/qMax(1,QFontMetrics(normal).height()));
            font.setPixelSize(pixel);
            while(QFontMetrics(font).height()>target && pixel>10) font.setPixelSize(--pixel);
            while(QFontMetrics(font).height()<target && pixel<target*2) font.setPixelSize(++pixel);
            QTextCharFormat fmt;
            fmt.setFont(font);
            fmt.setForeground(Qt::transparent);
            setFormat(0,1,fmt);
            setCurrentBlockState(int(qHash(l.directive)&0x7fffffff));
        } else {
            for(auto &p:colors(text,symbols)) setFormat(p.start,p.n,p.color);
            if(!source) {
                int indent=0;
                while(indent<text.size() && text.at(indent)==' ') ++indent;
                auto token=Lexer(text.mid(indent)).next();
                if(token.kind==TokenKind::Directive && token.spelling.size()>1) {
                    QTextCharFormat gap;
                    gap.setForeground(Qt::transparent);
                    gap.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                    gap.setFontLetterSpacing(18);
                    setFormat(indent,1,gap);
                } else if(indent) {
                    QTextCharFormat gap;
                    gap.setFontLetterSpacingType(QFont::AbsoluteSpacing);
                    gap.setFontLetterSpacing(qMax(0,6-QFontMetrics(normal).horizontalAdvance(" ")));
                    setFormat(0,indent,gap);
                }
            }
            setCurrentBlockState(0);
        }
    }
};
struct Folded final:QTextBlockUserData {};
class Gutter final: public QWidget {
public:
    std::function<void(QPainter &)> paint;
    std::function<void(QPoint)> press;
    void mousePressEvent(QMouseEvent *e) override {if(press && e->button()==Qt::LeftButton) press(e->pos());}
    using QWidget::QWidget;
    void paintEvent(QPaintEvent *) override {QPainter p(this);if(paint) paint(p);}
};
}
class Editor::Sheet final:public QPlainTextEdit {
    Editor *owner;
    CompletionIndex *symbols;
    Gutter *gutter;
    Highlight *highlight;
    QVector<Row> rows;
    QVector<QTextCursor> stops;
    int executionLine=0;
    QTreeWidget *popup;
    QLabel *tip;
    Suggestions choices;
    Str virtualSeparators;
    int heightUnit=21,margin=86;
    int columnOverride=-1,columnBlock=-1,anchor=-1;
    bool adjusting=false,preediting=false;
    Str composing;
    int compositionCursor=0;
    QTimer delay;
    int longest=0;
    const Row *row(int i) const {
        return !raw && i>=0 && i<rows.size() && !rows[i].columns.isEmpty()?&rows[i]:nullptr;
    }
    QRect area(QTextBlock block) const {
        auto r=blockBoundingGeometry(block).translated(contentOffset()).toAlignedRect();
        return {int(contentOffset().x()),r.top(),viewport()->width()+horizontalScrollBar()->value(),r.height()};
    }
    QRect cell(QTextBlock block,const Row &r,int column) const {
        auto bounds=area(block);
        int x=bounds.left();
        for(int i=0;i<column;++i) x+=r.columns[i].width;
        return {x,bounds.bottom()-heightUnit+1,r.columns[column].width,heightUnit};
    }
    int columnAt(const Row &r,QTextCursor c) const {
        if(columnBlock==c.blockNumber() && columnOverride>=0 && columnOverride<r.columns.size()) return columnOverride;
        for(int i=0;i<r.columns.size();++i)
            if(c.positionInBlock()<=r.columns[i].end) return i;
        return r.columns.size()-1;
    }
    void refreshGutter() {
        gutter->setGeometry(contentsRect().left(),contentsRect().top(),margin,viewport()->height());
        gutter->update();
        if(!raw) {
            auto bar=horizontalScrollBar();
            if(longest>viewport()->width()) bar->setMaximum(qMax(bar->maximum(),longest-viewport()->width()));
        }
    }
    void paintSide(QPainter &p) {
        p.fillRect(gutter->rect(),Qt::white);
        p.fillRect(0,0,19,gutter->height(),QColor("#ececec"));
        p.setFont(font());
        auto c=textCursor();
        auto marks=breakpoints();
        for(auto b=firstVisibleBlock();b.isValid();b=b.next()) {
            if(!b.isVisible()) continue;
            auto a=area(b);
            if(a.top()>viewport()->height()) break;
            int i=b.blockNumber();
            if(i<0 || i>=rows.size()) break;
            auto &r=rows[i];
            if(r.hidden && !raw) continue;
            auto number=raw?i+1:r.number;
            if(number<=0) continue;
            auto h=raw || r.columns.isEmpty()?a.height():heightUnit;
            auto y=a.bottom()-h+1;
            p.setPen(QColor("#0000cd"));
            p.drawText(QRect(0,y,margin-27,h),Qt::AlignRight|Qt::AlignVCenter,QString::number(number));
            if(!raw && r.finish>i) {
                auto pt=QPoint(margin-14,y+h/2);
                p.drawLine(pt-QPoint(3,0),pt+QPoint(3,0));
                if(r.folded) p.drawLine(pt-QPoint(0,3),pt+QPoint(0,3));
            }
            if(marks.contains(i+1)) {
                p.save();
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(QColor("#781014"));
                p.setBrush(QColor("#d62a27"));
                p.drawEllipse(QPoint(9,y+h/2),6,6);
                p.restore();
            }
            if(i+1==executionLine) {
                p.save();
                p.setPen(QColor("#463000"));p.setBrush(QColor("#ffde24"));
                p.translate(1,y+h/2);
                p.drawPolygon(QPolygon({{0,-3},{8,-3},{8,-7},{16,0},{8,7},{8,3},{0,3}}));
                p.restore();
            } else if(i==c.blockNumber() && hasFocus() && !marks.contains(i+1)) {
                p.setPen(QColor("#00278f"));
                p.drawText(QRect(1,y,17,h),Qt::AlignCenter,"→");
            }
        }
    }
    void clickGutter(QPoint point) {
        auto cursor=cursorForPosition({0,point.y()});
        int i=cursor.blockNumber();
        if(i<0 || i>=rows.size()) return;
        setFocus();
        if(point.x()<19) {toggleBreakpoint(i+1);return;}
        if(!raw && point.x()>=margin-24 && rows[i].finish>i) {toggleFold(i);return;}
        cursor.movePosition(QTextCursor::StartOfBlock);
        if(!cursor.movePosition(QTextCursor::NextBlock,QTextCursor::KeepAnchor))
            cursor.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
    void paintFlow(QPainter &p,QTextBlock block,const Row &r) {
        auto bounds=area(block);
        auto center=bounds.center().y();
        p.save();
        auto cursor=textCursor();
        if(r.ending && r.plainEnd && cursor.block()!=block &&
           (!cursor.hasSelection() || cursor.selectionEnd()<=block.position() ||
            cursor.selectionStart()>=block.position()+block.length()))
            p.fillRect(bounds,Qt::white);
        p.setPen(QPen(QColor("#888888"),1,Qt::DashLine));
        int step=qMax(1,fontMetrics().horizontalAdvance("    "));
        int x=bounds.left()+4;
        for(int k=0;k<r.depth;++k) {
            p.drawLine(x,bounds.top(),x,bounds.bottom());
            x+=step;
        }
        if(r.finish>block.blockNumber() || r.branch || r.ending) {
            if(r.branch || r.ending) p.drawLine(x,bounds.top(),x,center);
            if(!r.ending && !r.folded) p.drawLine(x,center,x,bounds.bottom());
            p.drawLine(x,center,x+14,center);
        }
        if(r.folded) {
            p.setPen(QColor("#505050"));
            QTextCursor end(block);end.movePosition(QTextCursor::EndOfBlock);
            p.drawText(cursorRect(end).right()+6,center+fontMetrics().ascent()/2,"…");
        }
        p.restore();
    }
    void paintTable(QPainter &p,QTextBlock b,const Row &r) {
        auto bounds=area(b);
        auto c=textCursor();
        p.fillRect(QRect(0,bounds.top(),viewport()->width(),bounds.height()),Qt::white);
        auto palette=QApplication::palette();
        for(int i=0;i<r.columns.size();++i) {
            auto &col=r.columns[i];
            auto rect=cell(b,r,i);
            if(rect.left()>viewport()->width()) break;
            if(r.head) {
                auto caption=rect.translated(0,-heightUnit);
                p.setPen(QColor("#888888"));
                p.fillRect(caption,header(r.tag));
                p.drawLine(caption.topLeft(),caption.topRight());
                p.drawLine(caption.topLeft(),caption.bottomLeft());
                if(i==r.columns.size()-1) p.drawLine(caption.topRight(),caption.bottomRight());
                p.setPen(Qt::black);
                p.drawText(caption.adjusted(5,0,-2,0),Qt::AlignLeft|Qt::AlignVCenter,col.title);
            }
            int begin=b.position()+col.begin,end=b.position()+col.end;
            bool selected=c.hasSelection() && c.selectionStart()<=begin && c.selectionEnd()>=end &&
                          (c.selectionEnd()>begin || begin<end);
            bool focus=c.block()==b && columnAt(r,c)==i && hasFocus();
            auto color=selected?palette.highlight().color():QColor(Qt::white);
            p.fillRect(rect,color);
            p.setPen(QColor("#888888"));
            p.drawLine(rect.topLeft(),rect.bottomLeft());
            if(i==r.columns.size()-1) p.drawLine(rect.topRight(),rect.bottomRight());
            if(r.head) p.drawLine(rect.topLeft(),rect.topRight());
            p.drawLine(rect.bottomLeft(),rect.bottomRight());
            bool link=i==1 || (i==0 && (r.tag=="子程序" || r.tag=="类" || r.tag=="程序集"));
            auto ink=link?QColor("#0000cc"):QColor("#151515");
            if(col.check) {
                if(!col.value.isEmpty()) {
                    p.setPen(QPen(selected?Qt::white:QColor("#af0000"),1.7));
                    auto m=rect.center();
                    p.drawPolyline(QPolygon({m+QPoint(-4,0),m+QPoint(-1,3),m+QPoint(5,-3)}));
                }
                continue;
            }
            int pad=5;
            int start=qBound(0,c.selectionStart()-begin,col.value.size());
            int last=qBound(0,c.selectionEnd()-begin,col.value.size());
            int base=rect.top()+(rect.height()-fontMetrics().height())/2+fontMetrics().ascent();
            p.setPen(selected?Qt::white:ink);
            auto shown=col.value;
            if(focus && preediting) shown.insert(qBound(0,c.position()-begin,shown.size()),composing);
            p.save();p.setClipRect(rect.adjusted(1,1,-1,-1));
            p.drawText(rect.left()+pad,base,shown);
            p.restore();
            if(!selected && start<last) {
                int x=rect.left()+pad+fontMetrics().horizontalAdvance(col.value.left(start));
                int w=fontMetrics().horizontalAdvance(col.value.mid(start,last-start));
                p.fillRect(QRect(x,rect.top()+1,w,rect.height()-1),palette.highlight());
                p.setPen(Qt::white);p.drawText(x,base,col.value.mid(start,last-start));
            }
            if(focus && !c.hasSelection()) {
                int x=rect.left()+pad+fontMetrics().horizontalAdvance(col.value.left(qBound(0,c.position()-begin,col.value.size())));
                p.setPen(Qt::black);
                if(preediting) {
                    p.drawLine(x,base+2,x+fontMetrics().horizontalAdvance(composing),base+2);
                    x+=fontMetrics().horizontalAdvance(composing.left(compositionCursor));
                }
                p.drawLine(x,rect.top()+3,x,rect.bottom()-2);
            }
        }
    }
    void paintEvent(QPaintEvent *e) override {
        QPlainTextEdit::paintEvent(e);
        if(raw) return;
        QPainter p(viewport());p.setFont(font());
        for(auto b=firstVisibleBlock();b.isValid();b=b.next()) {
            if(!b.isVisible()) continue;
            auto y=area(b);
            if(y.top()>e->rect().bottom()) break;
            if(y.bottom()<e->rect().top()) continue;
            auto r=row(b.blockNumber());
            if(r) paintTable(p,b,*r);
            else if(b.blockNumber()<rows.size()) paintFlow(p,b,rows[b.blockNumber()]);
        }
    }
    void resizeEvent(QResizeEvent *event) override {
        QPlainTextEdit::resizeEvent(event);
        refreshGutter();
    }
    void locate(int index,int column,int pos=-1,bool keep=false) {
        auto r=row(index);
        auto b=document()->findBlockByNumber(index);
        if(!r || !b.isValid()) return;
        column=qBound(0,column,r->columns.size()-1);
        auto &col=r->columns[column];
        auto cursor=textCursor();
        cursor.setPosition(b.position()+(pos<0?col.end:qBound(col.begin,pos,col.end)),keep?QTextCursor::KeepAnchor:QTextCursor::MoveAnchor);
        setTextCursor(cursor);
        columnBlock=index;columnOverride=column;
        ensureCursorVisible();
        viewport()->update();
    }
    int hit(QPoint pt,int &column,QTextBlock &block) const {
        auto c=cursorForPosition(pt);
        block=c.block();
        auto r=row(block.blockNumber());
        column=-1;
        if(!r) return c.position();
        for(int i=0;i<r->columns.size();++i) {
            auto rect=cell(block,*r,i);
            if(pt.x()>rect.right() && i+1<r->columns.size()) continue;
            column=i;
            auto &col=r->columns[i];
            int x=pt.x()-rect.left()-5;
            int pos=0,last=0;
            for(;pos<col.value.size();++pos) {
                int width=fontMetrics().horizontalAdvance(col.value.left(pos+1));
                if(x<(last+width)/2) break;
                last=width;
            }
            return block.position()+qMin(col.end,col.begin+pos);
        }
        return c.position();
    }
    void toggle(const Row &r,int i) {
        auto cursor=textCursor();
        auto l=splitLine(cursor.block().text(),1,owner->file);
        auto values=cells(l);
        values[i]=values[i].isEmpty()?r.columns[i].title:Str{};
        auto updated=decl(l,values);
        cursor.setPosition(cursor.block().position());
        cursor.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
        cursor.insertText(updated);
        locate(cursor.blockNumber(),i);
    }
    void mousePressEvent(QMouseEvent *e) override {
        closePopup();
        int col;
        QTextBlock b;
        int pos=hit(e->pos(),col,b);
        bool extend=e->modifiers()&Qt::ShiftModifier;
        anchor=-1;
        if(e->button()!=Qt::LeftButton || col<0) {
            QPlainTextEdit::mousePressEvent(e);
            if(e->button()==Qt::LeftButton) anchor=textCursor().anchor();
            return;
        }
        locate(b.blockNumber(),col,pos-b.position(),extend);
        anchor=textCursor().anchor();
        auto r=row(b.blockNumber());
        if(r && !extend && r->columns[col].check && e->y()>=cell(b,*r,col).top()) {
            toggle(*r,col);
            anchor=-1;
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(anchor<0 || !(e->buttons()&Qt::LeftButton)) return QPlainTextEdit::mouseMoveEvent(e);
        int col;
        QTextBlock b;
        int pos=hit(e->pos(),col,b);
        QTextCursor c(document());c.setPosition(anchor);
        c.setPosition(pos,QTextCursor::KeepAnchor);
        setTextCursor(c);
        ensureCursorVisible();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        anchor=-1;
        QPlainTextEdit::mouseReleaseEvent(e);
    }
    void mouseDoubleClickEvent(QMouseEvent *e) override {
        int col;
        QTextBlock b;
        hit(e->pos(),col,b);
        if(col<0) return QPlainTextEdit::mouseDoubleClickEvent(e);
        auto span=row(b.blockNumber())->columns[col];
        QTextCursor c(b);
        c.setPosition(b.position()+span.begin);
        c.setPosition(b.position()+span.end,QTextCursor::KeepAnchor);
        setTextCursor(c);
    }

    QRect caret() const {
        auto c=textCursor();
        auto r=row(c.blockNumber());
        if(!r) return cursorRect();
        auto ix=columnAt(*r,c);
        auto rect=cell(c.block(),*r,ix);
        auto &col=r->columns[ix];
        int x=fontMetrics().horizontalAdvance(col.value.left(qBound(0,c.positionInBlock()-col.begin,col.value.size())));
        if(preediting) x+=fontMetrics().horizontalAdvance(composing.left(compositionCursor));
        return {rect.left()+5+x,rect.top(),2,rect.height()};
    }
    QVariant inputMethodQuery(Qt::InputMethodQuery query) const override {
        if(query==Qt::ImCursorRectangle && row(textCursor().blockNumber()))
            return caret().translated(viewport()->pos());
        return QPlainTextEdit::inputMethodQuery(query);
    }
    static int fieldAt(const Row &r,int column) {
        if(r.tag=="子程序" && column>3) return column-1;
        if(r.tag=="参数" && column>4) return column-2;
        return column;
    }
    void prepareColumn() {
        auto cursor=textCursor();
        auto r=row(cursor.blockNumber());
        if(!r || cursor.hasSelection()) return;
        auto col=columnAt(*r,cursor);
        auto cell=r->columns[col];
        if(cell.check) return;
        int realColumn=fieldAt(*r,col);
        auto line=splitLine(cursor.block().text(),1,{});
        if(cell.missing) {
            int add=realColumn-line.fields.size()+1;
            cursor.setPosition(cursor.block().position()+cell.end);
            cursor.insertText(Str(", ").repeated(add));
        } else if(cursor.positionInBlock()<cell.begin || cursor.positionInBlock()>cell.end)
            cursor.setPosition(cursor.block().position()+cell.begin);
        if(realColumn==0 && cursor.positionInBlock()>0 &&
           cursor.block().text().left(cursor.positionInBlock()).endsWith(line.directive) && cell.value.isEmpty())
            cursor.insertText(" ");
        setTextCursor(cursor);
    }
    void inputMethodEvent(QInputMethodEvent *e) override {
        composing=e->preeditString();
        compositionCursor=composing.size();
        for(auto &a:e->attributes()) if(a.type==QInputMethodEvent::Cursor) compositionCursor=a.start;
        preediting=!composing.isEmpty();
        auto transaction=textCursor();
        bool edit=!e->commitString().isEmpty() && row(transaction.blockNumber()) && !transaction.hasSelection();
        if(edit) {transaction.beginEditBlock();prepareColumn();}
        QPlainTextEdit::inputMethodEvent(e);
        if(edit) transaction.endEditBlock();
        if(preediting) closePopup();
        else if(!e->commitString().isEmpty()) delay.start();
    }
    void insertFromMimeData(const QMimeData *data) override {
        auto transaction=textCursor();
        bool inCell=row(transaction.blockNumber()) && !transaction.hasSelection();
        if(inCell) {transaction.beginEditBlock();prepareColumn();}
        QPlainTextEdit::insertFromMimeData(data);
        if(inCell) transaction.endEditBlock();
    }
    void closePopup() {
        delay.stop();
        popup->hide();tip->hide();
    }
    void focusOutEvent(QFocusEvent *e) override {
        closePopup();
        QPlainTextEdit::focusOutEvent(e);
    }
    void hideEvent(QHideEvent *e) override {closePopup();QPlainTextEdit::hideEvent(e);}
    void positionPopup(QWidget *widget,int y) {
        auto cursor=caret();
        QPoint pos=viewport()->mapToGlobal(cursor.bottomLeft()+QPoint(0,2+y));
        auto screen=QGuiApplication::screenAt(pos);
        if(!screen) screen=QGuiApplication::primaryScreen();
        auto bounds=screen->availableGeometry();
        pos.setX(qMax(bounds.left(),qMin(pos.x(),bounds.right()-widget->width())));
        if(pos.y()+widget->height()>bounds.bottom())
            pos.setY(qMax(bounds.top(),viewport()->mapToGlobal(cursor.topLeft()).y()-widget->height()-2));
        widget->move(pos);widget->show();
    }
    void describe(int i) {
        if(i<0 || i>=choices.entries.size()) return;
        auto &entry=choices.entries[i];
        if(owner->describe) owner->describe(entry.description());
    }
    void accept(int index) {
        if(index<0 || index>=choices.entries.size()) return;
        auto entry=choices.entries[index];
        closePopup();
        QTextCursor c=textCursor();
        int start=c.block().position();
        c.setPosition(start+choices.start);
        c.setPosition(start+choices.end,QTextCursor::KeepAnchor);
        auto right=c.block().text().mid(choices.end).trimmed();
        auto value=virtualSeparators+entry.name;
        int back=0;
        if(entry.callable && !right.startsWith('(') && !right.startsWith("（")) {
            value+=" ()";
            if(!entry.args.isEmpty() || entry.variadic || entry.category=="流程控制") back=1;
        } else if(choices.directive && !entry.callable && entry.category=="声明" && right.isEmpty()) value+=" ";
        c.beginEditBlock();c.insertText(value);c.endEditBlock();
        if(back) c.movePosition(QTextCursor::PreviousCharacter);
        setTextCursor(c);
        if(back) complete(false);
    }
    bool popupKey(QKeyEvent *e) {
        if(e->key()==Qt::Key_Escape && (popup->isVisible() || tip->isVisible())) {closePopup();return true;}
        if(!popup->isVisible()) return false;
        int i=popup->indexOfTopLevelItem(popup->currentItem());
        switch(e->key()) {
        case Qt::Key_Tab: case Qt::Key_Return: case Qt::Key_Enter:accept(i);return true;
        case Qt::Key_Up:--i;break;
        case Qt::Key_Down:++i;break;
        case Qt::Key_PageUp:i-=8;break;
        case Qt::Key_PageDown:i+=8;break;
        default:return false;
        }
        i=qBound(0,i,popup->topLevelItemCount()-1);
        popup->setCurrentItem(popup->topLevelItem(i));
        popup->scrollToItem(popup->currentItem());
        describe(i);
        return true;
    }
    bool tableKey(QKeyEvent *e) {
        auto c=textCursor();
        auto r=row(c.blockNumber());
        if(!r || c.hasSelection()) return false;
        int key=e->key();
        auto col=columnAt(*r,c);
        auto &s=r->columns[col];
        bool shift=e->modifiers()&Qt::ShiftModifier;
        if(s.check && key==Qt::Key_Space) {toggle(*r,col);return true;}
        if(key==Qt::Key_Tab || key==Qt::Key_Backtab ||
           (key==Qt::Key_Right && !shift && c.positionInBlock()>=s.end) ||
           (key==Qt::Key_Left && !shift && c.positionInBlock()<=s.begin)) {
            auto next=(key==Qt::Key_Backtab || key==Qt::Key_Left || shift)?col-1:col+1;
            if(next>=0 && next<r->columns.size()) {
                locate(c.blockNumber(),next,key==Qt::Key_Right?0:-1);
                return true;
            }
            if(!c.movePosition(next<0?QTextCursor::PreviousBlock:QTextCursor::NextBlock)) return true;
            if(next<0) c.movePosition(QTextCursor::EndOfBlock);
            setTextCursor(c);return true;
        }
        if(key==Qt::Key_Home || key==Qt::Key_End) {
            locate(c.blockNumber(),col,key==Qt::Key_Home?s.begin:s.end,shift);
            return true;
        }
        if(key==Qt::Key_Up || key==Qt::Key_Down) {
            auto move=key==Qt::Key_Up?QTextCursor::PreviousBlock:QTextCursor::NextBlock;
            if(!c.movePosition(move,shift?QTextCursor::KeepAnchor:QTextCursor::MoveAnchor)) return true;
            if(row(c.blockNumber())) locate(c.blockNumber(),col,-1,shift);
            else setTextCursor(c);
            return true;
        }
        if(key==Qt::Key_Return || key==Qt::Key_Enter) {
            c.movePosition(QTextCursor::EndOfBlock);c.insertBlock();setTextCursor(c);
            return true;
        }
        if(key==Qt::Key_Backspace && c.positionInBlock()<=s.begin) {
            if(col>0) locate(c.blockNumber(),col-1);
            else if(s.value.isEmpty()) {
                c.select(QTextCursor::BlockUnderCursor);c.removeSelectedText();setTextCursor(c);
            }
            return true;
        }
        if(key==Qt::Key_Delete && c.positionInBlock()>=s.end) return true;
        if(s.check && !e->text().isEmpty() && e->text()[0].isPrint()) return true;
        return false;
    }
    void indentSelection(bool outdent) {
        auto c=textCursor();
        auto first=document()->findBlock(c.selectionStart());
        int n=document()->findBlock(c.selectionEnd()-1).blockNumber();
        c.beginEditBlock();
        for(auto b=first;b.isValid() && b.blockNumber()<=n;b=b.next()) {
            if(!b.isVisible() || row(b.blockNumber())) continue;
            c.setPosition(b.position());
            if(!outdent) c.insertText("    ");
            else {
                auto text=b.text();
                int count=0;
                if(text.startsWith('\t')) count=1;
                else while(count<4 && count<text.size() && text[count]==' ') ++count;
                c.setPosition(b.position()+count,QTextCursor::KeepAnchor);
                c.removeSelectedText();
            }
        }
        c.endEditBlock();
        c.setPosition(first.position());
        c.setPosition(document()->findBlockByNumber(n).position(),QTextCursor::KeepAnchor);
        c.movePosition(QTextCursor::EndOfBlock,QTextCursor::KeepAnchor);
        setTextCursor(c);
    }
    void newLine() {
        static const QMap<Str,Str> closing{{"如果","否则\n.如果结束"},{"如果真","如果真结束"},
            {"判断开始","默认\n.判断结束"},{"计次循环首","计次循环尾 ()"},{"变量循环首","变量循环尾 ()"},
            {"判断循环首","判断循环尾 ()"},{"循环判断首","循环判断尾 ()"}};
        auto c=textCursor();
        auto line=c.block().text();
        auto prefix=line.left(c.positionInBlock());
        int leading=0;
        while(leading<prefix.size() && prefix.at(leading).isSpace()) ++leading;
        auto indent=prefix.left(leading);
        auto initial=Lexer(prefix.mid(leading)).next();
        auto tag=initial.kind==TokenKind::Directive?initial.spelling.mid(1):Str{};
        auto next=c.block().next();
        bool pair=closing.contains(tag) && c.atBlockEnd() && (!next.isValid() ||
            next.text().trimmed().startsWith(".子程序") || (!next.text().startsWith(indent+"    ") &&
            !next.text().trimmed().startsWith("."+closing.value(tag).section('\n',0,0).section(' ',0,0))));
        int position=c.position();
        auto step=indent;
        if(closing.contains(tag) || tag=="否则" || tag=="判断" || tag=="默认") step+="    ";
        c.beginEditBlock();
        c.insertText("\n"+step);position=c.position();
        if(pair) c.insertText("\n"+indent+"."+Str(closing[tag]).replace("\n","\n"+indent));
        c.endEditBlock();
        c.setPosition(position);setTextCursor(c);ensureCursorVisible();
    }
    void keyPressEvent(QKeyEvent *e) override {
        if(popupKey(e)) return;
        bool ctrl=e->modifiers()&(Qt::ControlModifier|Qt::MetaModifier);
        if(ctrl && e->key()==Qt::Key_Space) {complete(true);return;}
        if(e->key()==Qt::Key_F12) {definition();return;}
        closePopup();
        if(!ctrl && tableKey(e)) return;
        auto c=textCursor();
        if(!ctrl && (e->key()==Qt::Key_Return || e->key()==Qt::Key_Enter) && !c.hasSelection()) {newLine();return;}
        if(e->key()==Qt::Key_Tab || e->key()==Qt::Key_Backtab) {
            bool back=e->key()==Qt::Key_Backtab || (e->modifiers()&Qt::ShiftModifier);
            if(c.hasSelection()) indentSelection(back);
            else if(back) {
                int count=0;
                while(count<4 && c.positionInBlock()>count && c.block().text().at(c.positionInBlock()-count-1)==' ') ++count;
                c.movePosition(QTextCursor::PreviousCharacter,QTextCursor::KeepAnchor,count);c.removeSelectedText();
            } else c.insertText(Str(4-c.positionInBlock()%4,' '));
            return;
        }
        auto input=e->text();
        if(!ctrl && !c.hasSelection() && !input.isEmpty() && Str(")）]］}｝”").contains(input) &&
           c.block().text().mid(c.positionInBlock(),1)==input) {
            c.movePosition(QTextCursor::Right);setTextCursor(c);return;
        }
        bool edit=!ctrl && row(c.blockNumber()) && !c.hasSelection() && !input.isEmpty() && input.front().isPrint();
        if(edit) {c.beginEditBlock();prepareColumn();}
        QPlainTextEdit::keyPressEvent(e);
        if(edit) c.endEditBlock();
        if(!ctrl && (e->key()==Qt::Key_Backspace || (!input.isEmpty() && input.front().isPrint()))) delay.start();
    }


    void foldRanges() {
        QVector<int> stack;
        int method=-1,unit=-1;
        auto close=[&](int &index,int end) {
            if(index>=0) rows[index].finish=end;
            index=-1;
        };
        for(int i=0;i<rows.size();++i) {
            auto &r=rows[i];
            r.finish=-1;r.ending=false;r.branch=false;
            auto &tag=r.tag;
            bool startUnit=tag=="程序集" || tag=="类";
            if(startUnit || tag=="子程序" || tag=="数据类型" || tag=="DLL命令" || tag=="外部命令") {
                close(method,i-1);
                if(startUnit) {close(unit,i-1);unit=i;}
                if(tag=="子程序" || tag=="数据类型" || tag=="DLL命令" || tag=="外部命令") method=i;
                stack.clear();
            }
            if(r.hidden) continue;
            bool tail=tag.endsWith("结束") || tag.endsWith("循环尾") || tag=="循环判断尾";
            r.branch=tag=="否则" || tag=="判断" || tag=="默认";
            if(tail && !stack.isEmpty()) {
                r.ending=true;
                rows[stack.takeLast()].finish=i;
            }
            r.depth=qMax(0,stack.size()-int(r.branch));
            if(tag=="如果" || tag=="如果真" || tag=="判断开始" || tag.endsWith("循环首") || tag=="循环判断首")
                stack.append(i);
        }
        close(method,rows.size()-1);
        close(unit,rows.size()-1);
    }
    void updateVisibility() {
        int last=-1;
        bool changed=false;
        for(auto b=document()->firstBlock();b.isValid();b=b.next()) {
            int index=b.blockNumber();
            if(index>=rows.size()) break;
            auto &r=rows[index];
            r.folded=b.userData() && r.finish>index;
            if(!r.folded && b.userData()) b.setUserData(nullptr);
            bool show=raw || (!r.hidden && index>last);
            if(show && r.folded) last=r.finish;
            if(show==b.isVisible()) continue;
            b.setVisible(show);b.setLineCount(show?1:0);
            changed=true;
        }
        if(changed) document()->documentLayout()->update();
    }
    void reveal(int line) {
        if(raw || line<0 || line>=rows.size()) return;
        bool changed=false;
        for(int i=0;i<line;++i) if(rows[i].folded && rows[i].finish>=line) {
            document()->findBlockByNumber(i).setUserData(nullptr);
            changed=true;
        }
        if(changed) updateVisibility();
    }
    // Retain the projection for unchanged blocks. A line edit should never
    // re-tokenize a file containing thousands of complete method bodies.
    void rebuild(int start=0,int count=-1) {
        if(adjusting) return;
        QScopedValueRollback<bool> guard(adjusting,true);
        auto doc=document();
        int end=doc->blockCount();
        int delta=end-rows.size();
        if(count<0) {
            rows.clear();rows.resize(end);
        } else {
            start=qBound(0,start,end-1);
            if(delta>0) rows.insert(qMin(start,rows.size()),delta,Row{});
            else if(delta<0) rows.remove(start,-delta);
            end=qMin(end,start+count+1);
        }
        auto b=doc->findBlockByNumber(start);
        for(int i=start;i<end && b.isValid();++i,b=b.next()) {
            Row r;
            Line l;
            auto line=b.text();
            if(declarationRow(line,l)) r=tableRow(l,line,fontMetrics());
            r.tag=l.directive;
            r.plainEnd=r.tag.endsWith("结束") && l.comment.isEmpty() && l.fields.isEmpty();
            r.hidden=(l.directive=="版本" || l.directive=="支持库") && b.next().isValid();
            rows[i]=std::move(r);
        }
        longest=0;
        int number=0;
        for(int i=0;i<rows.size();) {
            auto &r=rows[i];
            if(r.hidden) {++i;continue;}
            r.number=++number;
            if(r.columns.isEmpty()) {++i;continue;}
            r.head=true;
            int j=i+1;
            while(j<rows.size() && !rows[j].columns.isEmpty() && sameTable(r.tag,rows[j].tag)) {
                auto &next=rows[j++];
                next.number=++number;
                next.head=false;
                for(int k=0;k<r.columns.size();++k) r.columns[k].width=qMax(r.columns[k].width,next.columns[k].width);
            }
            int width=8;
            for(auto &col:r.columns) width+=col.width;
            longest=qMax(longest,width);
            for(int l=i+1;l<j;++l)
                for(int k=0;k<r.columns.size();++k) rows[l].columns[k].width=r.columns[k].width;
            i=j;
        }
        foldRanges();updateVisibility();
        refreshGutter();viewport()->update();
    }
    int indexed=-1;
    void index() {
        if(symbols && indexed!=document()->revision()) {
            symbols->update(owner->file,toPlainText());
            indexed=document()->revision();
        }
    }
public:
    bool raw=false;
    QSet<int> breakpoints() const {
        QSet<int> result;
        for(auto &c:stops) if(!c.isNull()) result.insert(c.blockNumber()+1);
        return result;
    }
    int displayedLine(int n) const {
        return !raw && n>0 && n<=rows.size() && rows[n-1].number>0?rows[n-1].number:n;
    }
    void setBreakpoints(const QSet<int> &lines) {
        stops.clear();
        for(int n:lines) {
            auto block=document()->findBlockByNumber(n-1);
            if(block.isValid()) stops.append(QTextCursor(block));
        }
        gutter->update();
    }
    void toggleBreakpoint(int number) {
        auto marks=breakpoints();
        if(!marks.remove(number)) {
            auto block=document()->findBlockByNumber(number-1);
            if(!block.isValid()) return;
            auto line=splitLine(block.text(),number,owner->file);
            if(!line.directive.isEmpty() || line.text.isEmpty()) {
                static const QSet<Str> executable{"如果","如果真","否则","如果结束","如果真结束","判断开始",
                    "判断","默认","判断结束","判断循环首","判断循环尾","计次循环首","计次循环尾",
                    "循环判断首","循环判断尾","变量循环首","变量循环尾"};
                if(!executable.contains(line.directive)) {
                    if(owner->describe) owner->describe("请在可执行语句上设置断点。");
                    return;
                }
            }
            marks.insert(number);
        }
        setBreakpoints(marks);
        if(owner->breakpointsChanged) owner->breakpointsChanged();
    }
    void setExecutionLine(int number) {
        executionLine=number;
        QList<QTextEdit::ExtraSelection> lines;
        if(number>0) {
            auto block=document()->findBlockByNumber(number-1);
            if(block.isValid()) {
                QTextEdit::ExtraSelection line;
                line.format.setBackground(QColor("#fff3b6"));
                line.format.setProperty(QTextFormat::FullWidthSelection,true);
                line.cursor=QTextCursor(block);
                lines.append(line);
            }
        }
        setExtraSelections(lines);
        gutter->update();
    }
    Sheet(Editor *parent,CompletionIndex *index,const Str &text):QPlainTextEdit(parent),owner(parent),symbols(index) {
        setObjectName("source");setLineWrapMode(NoWrap);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
        auto f=font(); f.setPixelSize(12); setFont(f);
        heightUnit=qMax(21,fontMetrics().height()+3);
        setTabStopDistance(qMax(16,fontMetrics().horizontalAdvance("    ")));
        gutter=new Gutter(this);gutter->setObjectName("lineNumbers");
        gutter->paint=[this](QPainter &p){paintSide(p);};
        gutter->press=[this](QPoint pos){clickGutter(pos);};
        setViewportMargins(margin,0,0,0);
        setPlainText(text);
        highlight=new Highlight(document(),font(),heightUnit,symbols);
        highlight->rehighlight();
        popup=new QTreeWidget(this);
        popup->setObjectName("completion");
        popup->setHeaderHidden(true);popup->setRootIsDecorated(false);
        popup->setUniformRowHeights(true);popup->setColumnCount(3);
        popup->setStyleSheet("QTreeWidget {background:white; border:1px solid #777;} QTreeWidget::item {height:20px;} QTreeWidget::item:selected {color:white; background:#095db7;}");
        popup->setColumnWidth(0,145);popup->setColumnWidth(1,78);
        popup->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        tip=new QLabel(this);
        tip->setObjectName("signature");
        tip->setTextFormat(Qt::PlainText);
        tip->setStyleSheet("background:#ffffde;color:#121212;border:1px solid #444;padding:3px;");
        for(auto w:{static_cast<QWidget*>(tip),static_cast<QWidget*>(popup)}) {
            w->setWindowFlags(Qt::ToolTip|Qt::FramelessWindowHint|Qt::WindowDoesNotAcceptFocus);
            w->setFocusPolicy(Qt::NoFocus);w->setAttribute(Qt::WA_ShowWithoutActivating);
            w->hide();
        }
        connect(popup,&QTreeWidget::itemClicked,this,[this](QTreeWidgetItem *item){accept(popup->indexOfTopLevelItem(item));});
        popup->setMouseTracking(true);
        connect(popup,&QTreeWidget::itemEntered,this,[this](QTreeWidgetItem *item){
            popup->setCurrentItem(item);describe(popup->indexOfTopLevelItem(item));
        });
        delay.setInterval(90);delay.setSingleShot(true);
        connect(&delay,&QTimer::timeout,this,[this]{if(hasFocus()) complete(false);});
        connect(this,&QPlainTextEdit::updateRequest,this,[this]{refreshGutter();});
        connect(this,&QPlainTextEdit::cursorPositionChanged,this,[this]{
            columnBlock=-1;columnOverride=-1;
            if(!adjusting) closePopup();
            gutter->update();viewport()->update();
        });
        connect(document(),&QTextDocument::contentsChange,this,[this](int pos,int removed,int added) {
            if(adjusting || (!added && !removed)) return;
            auto first=document()->findBlock(qMax(0,pos-1));
            auto last=document()->findBlock(qMin(pos+added,document()->characterCount()-1));
            rebuild(first.blockNumber(),last.blockNumber()-first.blockNumber()+1);
        });
        connect(verticalScrollBar(),&QScrollBar::valueChanged,this,[this]{closePopup();});
        connect(horizontalScrollBar(),&QScrollBar::valueChanged,this,[this]{closePopup();});
        rebuild();
        go(1);
        document()->setModified(false);
    }
    void refreshColors() {
        QScopedValueRollback<bool> guard(adjusting,true);
        highlight->rehighlight();
        viewport()->update();
    }
    void sourceMode(bool plain) {
        if(raw==plain) return;
        closePopup();
        auto c=textCursor();
        raw=plain;highlight->source=raw;
        {
            QSignalBlocker silent(this);
            QScopedValueRollback<bool> guard(adjusting,true);
            highlight->rehighlight();
        }
        rebuild();
        if(!c.block().isVisible() && !c.hasSelection()) go(c.blockNumber()+1);
        else setTextCursor(c);
        ensureCursorVisible();
    }
    void toggleFold(int index=-1) {
        if(raw) return;
        auto line=index<0?textCursor().blockNumber():index;
        index=line;
        while(index>=0 && (rows[index].finish<line || rows[index].finish<=index)) --index;
        if(index<0) return;
        auto header=document()->findBlockByNumber(index);
        if(!rows[index].folded && textCursor().blockNumber()>index && textCursor().blockNumber()<=rows[index].finish)
            setTextCursor(QTextCursor(header));
        header.setUserData(rows[index].folded?nullptr:new Folded);
        updateVisibility();
        ensureCursorVisible();refreshGutter();viewport()->update();
    }
    void unfoldAll() {
        for(auto b=document()->firstBlock();b.isValid();b=b.next()) if(b.userData()) b.setUserData(nullptr);
        updateVisibility();
        ensureCursorVisible();refreshGutter();viewport()->update();
    }
    void go(int line) {
        reveal(line-1);
        auto b=document()->findBlockByNumber(qBound(0,line-1,document()->blockCount()-1));
        while(b.isValid() && !b.isVisible()) b=b.next();
        if(!b.isValid()) return;
        if(row(b.blockNumber())) locate(b.blockNumber(),0,0);
        else setTextCursor(QTextCursor(b));
        ensureCursorVisible();
    }
    void complete(bool force) {
        closePopup();
        if(!symbols || preediting || textCursor().hasSelection()) return;
        index();
        auto c=textCursor();
        auto text=c.block().text();
        auto cursor=c.positionInBlock();
        virtualSeparators.clear();
        if(auto r=row(c.blockNumber())) {
            auto column=columnAt(*r,c);
            const auto &cell=r->columns.at(column);
            if(cell.check) return;
            if(cell.missing) {
                auto l=splitLine(text,1,owner->file);
                int count=fieldAt(*r,column)-l.fields.size()+1;
                virtualSeparators=Str(", ").repeated(qMax(0,count));
                text.insert(cell.end,virtualSeparators);
                cursor=cell.end+virtualSeparators.size();
            }
        }
        choices=symbols->lookup(owner->file,c.blockNumber()+1,text,cursor,force);
        if(!virtualSeparators.isEmpty()) {
            choices.start-=virtualSeparators.size();
            choices.end-=virtualSeparators.size();
        }
        if(choices.entries.isEmpty() && choices.signature.isEmpty()) return;
        if(!choices.signature.isEmpty()) {
            tip->setText(choices.signature);
            tip->setWordWrap(false);
            tip->adjustSize();
            if(tip->width()>600) {
                tip->setWordWrap(true);tip->resize(560,tip->heightForWidth(560));
            }
            positionPopup(tip,0);
            if(owner->describe) owner->describe(choices.signature);
        }
        if(!choices.entries.isEmpty()) {
            popup->clear();
            int width=145;
            for(auto &entry:choices.entries) {
                auto item=new QTreeWidgetItem(popup,{entry.name,entry.category,entry.type});
                int icon=entry.callable?3:entry.category=="常量"?8:entry.category=="数据类型"?5:6;
                item->setIcon(0,art().strip(146,icon));
                width=qMax(width,fontMetrics().horizontalAdvance(entry.name)+32);
                item->setForeground(1,QColor("#555555"));
                item->setForeground(2,QColor("#004199"));
            }
            width=qMin(350,width);
            popup->setColumnWidth(0,width);
            popup->resize(width+204,20*qMin(10,choices.entries.size())+4);
            popup->setCurrentItem(popup->topLevelItem(0));
            popup->scrollToTop();
            positionPopup(popup,tip->isVisible()?tip->height():0);
            describe(0);
        }
    }
    void definition() {
        closePopup();index();
        if(!symbols) return;
        auto c=textCursor();
        auto found=symbols->lookup(owner->file,c.blockNumber()+1,c.block().text(),c.positionInBlock(),true,true);
        if(found.entries.isEmpty()) return;
        auto first=found.entries.first();
        if(owner->describe) owner->describe(first.description());
        if(first.file==owner->file) go(first.line);
        else if(!first.file.isEmpty() && owner->navigate) owner->navigate(first.file,first.line);
    }
};
Editor::Editor(const Str &path,const Str &text,CompletionIndex *index):file(path) {
    auto layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    sheet=new Sheet(this,index,text);
    layout->addWidget(sheet);
    setFocusProxy(sheet);
}
QWidget *Editor::currentWidget() const {return sheet;}
QPlainTextEdit *Editor::textEdit() const {return sheet;}
int Editor::currentIndex() const {return sheet->raw?1:0;}
void Editor::showSource(bool plain) {commit();sheet->sourceMode(plain);sheet->setFocus();}
Str Editor::source() const {return sheet->toPlainText();}
void Editor::commit() {if(sheet->hasFocus()) QGuiApplication::inputMethod()->commit();}
void Editor::go(int line) {commit();sheet->go(line);}
void Editor::insertText(const Str &s) {
    commit();
    auto c=sheet->textCursor();
    c.beginEditBlock();
    c.movePosition(QTextCursor::EndOfBlock);
    if(!c.block().text().trimmed().isEmpty()) c.insertBlock();
    c.insertText(s);
    c.endEditBlock();
    sheet->setTextCursor(c);
    sheet->ensureCursorVisible();
}
void Editor::appendText(const Str &s) {sheet->moveCursor(QTextCursor::End);insertText(s);}
void Editor::selectMethod(const Str &name,const Library::Signature &prototype) {
    commit();
    for(auto b=sheet->document()->firstBlock();b.isValid();b=b.next()) {
        Line l;
        if(declarationRow(b.text(),l) && l.directive=="子程序" && l.name()==name) {go(b.blockNumber()+1);return;}
    }
    auto declaration=".子程序 "+name;
    if(!prototype.result.isEmpty()) declaration+=", "+prototype.result;
    for(const auto &arg:prototype.args) declaration+="\n.参数 "+arg;
    appendText(declaration+"\n");
}
void Editor::undo() {commit();sheet->undo();}
void Editor::redo() {commit();sheet->redo();}
void Editor::transfer(int op) {
    commit();
    if(!op) sheet->cut();
    else if(op==1) sheet->copy();
    else sheet->paste();
}
void Editor::complete() {sheet->complete(true);}
void Editor::refreshColors() {sheet->refreshColors();}
void Editor::toggleFold() {sheet->toggleFold();}
void Editor::toggleBreakpoint() {sheet->toggleBreakpoint(sheet->textCursor().blockNumber()+1);}
void Editor::setBreakpoints(const QSet<int> &lines) {sheet->setBreakpoints(lines);}
QSet<int> Editor::breakpoints() const {return sheet->breakpoints();}
void Editor::setExecutionLine(int line) {sheet->setExecutionLine(line);}
int Editor::displayedLine(int line) const {return sheet->displayedLine(line);}
void Editor::unfoldAll() {sheet->unfoldAll();}
void Editor::definition() {sheet->definition();}
bool Editor::search(const Str &text) {
    auto doc=sheet->document();
    auto cursor=doc->find(text,sheet->textCursor().selectionEnd());
    if(cursor.isNull()) cursor=doc->find(text);
    if(cursor.isNull()) return false;
    sheet->go(cursor.blockNumber()+1);
    sheet->setTextCursor(cursor);
    sheet->ensureCursorVisible();
    return true;
}
} // namespace e::ide
