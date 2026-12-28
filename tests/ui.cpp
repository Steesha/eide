#include "workbench.hpp"
#include <QtTest/QTest>
#include <cstdio>

namespace e::ide {
class UiTest {
    static void check(bool value,const Str &msg) {require(value,"界面测试失败  "+msg);}
    static void flush() {
        QApplication::sendPostedEvents();
        QApplication::processEvents();
    }
public:
    static void run() {
        QTemporaryDir temp;
        check(temp.isValid(),"创建临时工程");
        auto path=temp.filePath("问候.eproj");
        Project::read("examples/窗口问候/窗口问候.eproj").write(path);
        Workbench w;
        w.open(path);w.show();flush();
        check(w.editor() && w.docs->count()==2 && !w.palettePane->isVisible(),"启动与代码页");
        auto editor=w.editor();
        auto sheet=editor->currentWidget();
        auto area=qobject_cast<QAbstractScrollArea*>(sheet);
        check(area,"表格视图");
        auto cell=sheet->findChild<QLineEdit*>("field");
        QTest::mouseDClick(area->viewport(),Qt::LeftButton,Qt::NoModifier,{110,102});
        flush();
        check(cell && cell->isVisible() && cell->text().contains("生成问候语"),"双击语句编辑");
        cell->setText("标签1.标题 ＝ “表格编辑”");
        QTest::keyClick(cell,Qt::Key_Tab);flush();
        if(cell->isVisible()) QTest::keyClick(cell,Qt::Key_Escape);
        w.codeView(true);
        check(editor->source().contains("表格编辑") && w.modified,"表格转源码");
        editor->undo();
        check(editor->source().contains("生成问候语"),"撤销表格编辑");
        w.formView();flush();
        auto d=w.designer();
        check(d && w.palettePane->isVisible() && w.left->currentIndex()==2,"窗口与组件箱");
        auto count=d->data()["组件"].toArray().size();
        auto tool=w.findChild<QToolButton*>("tool_按钮");
        check(tool,"按钮工具");
        QTest::mouseClick(tool,Qt::LeftButton);
        QTest::mousePress(d->viewport(),Qt::LeftButton,Qt::NoModifier,{35,180});
        QTest::mouseMove(d->viewport(),{123,216});
        QTest::mouseRelease(d->viewport(),Qt::LeftButton,Qt::NoModifier,{123,216});
        flush();
        check(d->data()["组件"].toArray().size()==count+1 && d->selected()["名称"]=="按钮2","画出按钮");
        auto title=w.props->findItems("标题",Qt::MatchExactly);
        check(!title.isEmpty(),"标题属性");
        w.props->item(title.first()->row(),1)->setText("按这里");
        flush();
        check(d->selected()["标题"]=="按这里","修改属性");
        d->undo();
        check(d->data()["组件"].toArray().last().toObject()["标题"]=="按钮","撤销属性");
        d->redo();d->select(count);
        check(d->selected()["标题"]=="按这里","重做属性");
        auto oldLeft=d->selected()["左边"].toInt();
        QTest::keyClick(d,Qt::Key_Right);
        check(d->selected()["左边"].toInt()==oldLeft+1,"键盘移动");
        QTest::mouseDClick(d->viewport(),Qt::LeftButton,Qt::NoModifier,{65,190});flush();
        check(w.editor()==editor && editor->source().contains(".子程序 _按钮2_被单击"),"创建事件子程序");
        editor->appendText("标签1.标题 ＝ “点到了”\n");
        check(w.save(false),"保存工程");
        auto saved=Project::read(path);
        auto src=saved.files[saved.paths("源码").first()];
        check(src.count(".子程序 _按钮2_被单击")==1 && src.contains("点到了"),"保存的事件与源码");
        auto obj=json(saved.files[saved.paths("窗口").first()])["组件"].toArray().last().toObject();
        check(obj["标题"]=="按这里" && obj["左边"].toInt()==oldLeft+1,"保存的组件");
        auto bytes=encodeLegacy(saved,libraryPath());
        auto restored=decodeLegacy(bytes,libraryPath());
        check(restored.files[restored.paths("源码").first()].contains("点到了"),"回写旧格式");
        w.runArguments=QStringList{"--ecc-test","--click=按钮2","--read=标签1.标题"};
        w.runAction->trigger();
        QElapsedTimer timer;timer.start();
        while(w.stopAction->isEnabled() && timer.elapsed()<30000) QTest::qWait(15);
        auto log=w.log->toPlainText();
        check(log.contains("点到了") && log.contains("退出码 0"),"IDE 编译运行\n"+log);
        check(!w.modified,"启动程序不应改动源码");
        w.removePage(w.docs->currentIndex());
        check(w.designer(),"切换回设计页");
        w.open(path);
        check(w.editor() && w.editor()->source().contains("点到了"),"重新打开工程");
        w.close();
    }
};
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    e::ide::classicStyle(app);
    try {e::ide::UiTest::run();std::puts("窗口设计、表格、事件、编译运行通过");return 0;}
    catch(const std::exception &e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
}
