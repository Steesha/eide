#include "libs/extensions.hpp"
#include "libs/window.hpp"
#include "libs/menu_design.hpp"
#include "rt.hpp"
#include <QApplication>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QPlainTextEdit>
#include <memory>
#include <stdexcept>

using namespace e::rt;
extern "C" i32 e_load_image(Object *,i32);
extern "C" void e_free_image(i32);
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
void menuEvents() {
    Window window({{"名称","测试窗口"}});
    auto actions=window.menus({
        QJsonObject{{"类型","菜单"},{"名称","文件"},{"标题","文件"},{"编号",84}},
        QJsonObject{{"类型","菜单"},{"名称","打开"},{"标题","打开"},{"编号",93},{"层次",1}}});
    auto *root=qobject_cast<QAction*>(actions.value("测试窗口.文件"));
    auto *item=qobject_cast<QAction*>(actions.value("测试窗口.打开"));
    auto *bar=window.findChild<QMenuBar*>();
    auto *style=makeExtension("超级菜单",{},window.client());
    check(style && bar && item && root && root->menu(),"超级菜单创建");
    auto api=extension(style);
    QString path;
    int hidden=0;
    check(api && api->bind(style,"被点燃",[&](QVariantList *values){
        path=values->value(0).toString();return 0;
    }) && api->bind(style,"被关闭",[&](QVariantList *){++hidden;return 0;}),"绑定菜单事件");
    item->hover();
    root->menu()->aboutToHide();
    check(path=="测试窗口.打开" && hidden==1,"菜单信号包含实际组件");
    style->setEnabled(false);
    root->menu()->aboutToHide();
    check(hidden==1,"禁用后不通知");
    style->setEnabled(true);
    QImage tile(8,8,QImage::Format_RGB32);
    const QColor ink(20,108,86);
    tile.fill(ink);
    QBuffer buffer;
    buffer.open(QIODevice::WriteOnly);
    check(tile.save(&buffer,"PNG"),"菜单底图测试");
    Text bytes(buffer.data());
    int handle=e_load_image(&bytes,0);
    check(handle>0 && api->write(style,"菜单条底图",QString::number(handle)),"设置底图");
    window.show();
    QApplication::processEvents();
    auto picture=bar->grab().toImage();
    check(!picture.isNull() && picture.pixelColor(picture.width()-12,picture.height()/2)==ink,
          "菜单条底图应显示在未选中的菜单区");
    check(api->write(style,"菜单条底图","0"),"清除菜单条底图");
    e_free_image(handle);
    auto variant=QVariant::fromValue(static_cast<QObject*>(item));
    api->command(style,0,{variant,3});
    const auto index=api->readBytes(style,"菜单项图片索引");
    check(index && index->size()==10 && e::menu::integer(*index,2)==93 && e::menu::integer(*index,6)==3,
          "菜单图片绑定使用项目原编号");
    e::menu::Design input,output;
    input.select(4);
    input.indices=*index;
    input.suffix+=QByteArray("private");
    input.images=buffer.data();
    const auto raw=input.encode();
    check(output.restore(raw) && output.encode()==raw && !output.restore(raw.left(49)),
          "私有字段保留且截断的数据不会读取");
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
        menuEvents();
        return 0;
    } catch(const std::exception &e) {
        std::fprintf(stderr,"%s\n",e.what());
        return 1;
    }
}
