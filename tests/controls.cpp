#include "libs/extensions.hpp"
#include "rt.hpp"
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPlainTextEdit>
#include <memory>
#include <stdexcept>

using namespace e::rt;
extern "C" NativeObject *e_os_drop_new();
extern "C" i32 e_os_drop_register(NativeObject *receiver,i32 id,i32 enable);

namespace {
QVector<QPair<QString,QString>> events;
template<int kind>
i32 received(const QVariantList *values) {
    events.append(qMakePair(QString::number(kind),values->value(0).toString()));
    return 0;
}
void check(bool ok,const char *reason) {
    if(!ok) throw std::runtime_error(reason);
}
bool deliver(QWidget &widget,const QMimeData &mime,Qt::DropAction operation=Qt::CopyAction) {
    QDragEnterEvent enter(QPoint(10,10),operation,&mime,Qt::LeftButton,Qt::NoModifier);
    QCoreApplication::sendEvent(&widget,&enter);
    if(!enter.isAccepted()) return false;
    QDropEvent drop(QPointF(10,10),operation,&mime,Qt::LeftButton,Qt::NoModifier);
    QCoreApplication::sendEvent(&widget,&drop);
    return drop.isAccepted();
}
void dropEvents() {
    std::unique_ptr<NativeObject> a(e_os_drop_new()),b(e_os_drop_new());
    a->handlers.insert("得到文本",received<1>);
    a->handlers.insert("得到超文本",received<2>);
    a->handlers.insert("得到url",received<3>);
    a->handlers.insert("得到文件",received<4>);
    QWidget target;
    target.show();
    auto id=controlHandle(&target);
    check(!target.acceptDrops() && e_os_drop_register(a.get(),id,1) && target.acceptDrops() &&
          !e_os_drop_register(b.get(),id,1),"拖放独占登记");
    QMimeData text;
    text.setText("第一行\n第二行");
    check(!deliver(target,text) && events.isEmpty(),"默认关闭");
    a->setProperty("接收文本",true);
    check(!deliver(target,text,Qt::MoveAction) && events.isEmpty(),"只允许复制");
    check(deliver(target,text) && events.size()==1 && events.last()==qMakePair(QString("1"),text.text()),"文本事件");
    text.setHtml("<p>文本</p>");
    a->setProperty("接收超文本",true);
    check(deliver(target,text) && events.size()==2 && events.last()==qMakePair(QString("2"),text.html()),"超文本事件");
    QMimeData url;
    url.setUrls({QUrl("https://example.invalid/test")});
    a->setProperty("接收URL",true);
    check(deliver(target,url) && events.size()==3 && events.last()==qMakePair(QString("3"),url.urls()[0].toString()),"URL 事件");
    QMimeData files;
    auto first=QDir::temp().absoluteFilePath("甲 1.ecc"),second=QDir::temp().absoluteFilePath("乙.eproj");
    files.setUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second)});
    a->setProperty("接收文件",true);
    auto paths=QDir::toNativeSeparators(first)+"\r\n"+QDir::toNativeSeparators(second);
    check(deliver(target,files) && events.size()==4 && events.last()==qMakePair(QString("4"),paths),"文件列表事件");
    a->setProperty("禁止",true);
    check(!deliver(target,text) && events.size()==4,"禁止接收");
    check(!e_os_drop_register(b.get(),id,0) && e_os_drop_register(a.get(),id,0) &&
          !target.acceptDrops() && !deliver(target,text),"撤消只影响已登记的组件");
    QPlainTextEdit edit;
    edit.setAcceptDrops(true);
    edit.show();
    a->setProperty("禁止",false);
    check(e_os_drop_register(a.get(),controlHandle(&edit),1) && deliver(*edit.viewport(),text) &&
          events.size()==5 && edit.toPlainText().isEmpty(),"编辑框视口接收事件且不重复插入");
    auto removed=new QWidget;
    auto oldId=controlHandle(removed);
    check(e_os_drop_register(a.get(),oldId,1),"登记临时窗口");
    delete removed;
    check(!e_os_drop_register(a.get(),oldId,1),"已销毁组件句柄失效");
    a.reset();
    check(edit.acceptDrops() && e_os_drop_register(b.get(),controlHandle(&edit),1),"析构释放登记并保留初始状态");
}
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    try {
        dropEvents();
        return 0;
    } catch(const std::exception &e) {
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}
