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
    static void debugger(Workbench &w) {
        auto paused=[&](int row,int depth) {
            QElapsedTimer timer;timer.start();
            while(!w.paused && w.stopAction->isEnabled() && timer.elapsed()<15000) QTest::qWait(10);
            check(w.paused && w.editor() && w.editor()->textEdit()->textCursor().blockNumber()+1==row &&
                  w.calls->topLevelItemCount()==depth && w.selectedFrame==0,
                  Str("调试器停在 %1 行，应有 %2 层调用\n").arg(row).arg(depth)+w.log->toPlainText());
        };
        auto finish=[&] {
            QElapsedTimer timer;timer.start();
            while(w.stopAction->isEnabled() && timer.elapsed()<10000) QTest::qWait(10);
            check(!w.stopAction->isEnabled() && !w.paused && w.runAction->isEnabled() && !w.debugSocket &&
                  w.calls->topLevelItemCount()==0 && !w.debugServer.isListening(),"运行后释放调试会话");
        };
        w.open("examples/循环求和/循环求和.eproj");flush();
        const Str main="源码/程序集1.ecc",other="源码/运算.ecc";
        QApplication::setActiveWindow(&w);
        w.activate(main,6);flush();
        auto page=w.editor();
        auto gutter=page->findChild<QWidget*>("lineNumbers");
        check(gutter && gutter->isVisible(),"断点栏可见");
        auto edit=page->textEdit();
        QTest::mouseClick(gutter,Qt::LeftButton,Qt::NoModifier,{8,edit->cursorRect().center().y()});flush();
        check(page->breakpoints()==QSet<int>{6} && !w.modified,"点左侧设置断点");
        QTest::keyClick(edit,Qt::Key_F9);flush();
        check(page->breakpoints().isEmpty(),"F9 去掉断点");
        QTest::keyClick(edit,Qt::Key_F9);flush();
        check(page->breakpoints()==QSet<int>{6},"F9 设置断点");
        w.addWatch("数列[3]");w.addWatch("合计");
        w.removePage(w.docs->currentIndex());w.activate(main);flush();
        check(w.editor()->breakpoints()==QSet<int>{6},"重新打开源码页保留断点");
        w.runAction->trigger();paused(6,1);
        check(w.currentFile()==main && w.watches->topLevelItem(0)->text(1)=="5" &&
              w.variables->topLevelItem(0)->childCount()==5,"暂停时可查看整数数组及监视项");
        QTest::keyClick(w.editor()->textEdit(),Qt::Key_F11);paused(7,2);
        check(w.currentFile()==other && w.calls->topLevelItem(0)->text(0)=="求和","F11 跨文件进入子程序");
        w.calls->setCurrentItem(w.calls->topLevelItem(1));flush();
        check(w.currentFile()==main && w.variables->topLevelItemCount()==1,"切换到调用方的变量和位置");
        w.calls->setCurrentItem(w.calls->topLevelItem(0));flush();
        check(w.currentFile()==other && w.variables->topLevelItemCount()==3,"返回当前执行位置");
        QTest::keyClick(w.editor()->textEdit(),Qt::Key_F10);paused(8,2);
        check(w.watches->topLevelItem(1)->text(1)=="0","单步前的监视值");
        w.stepOverAction->trigger();paused(9,2);
        check(w.watches->topLevelItem(1)->text(1)=="2","单步后刷新监视值");
        check(w.calls->topLevelItem(0)->text(3)=="8" && w.statusBar()->currentMessage().contains("第 8 行"),
              "表格视图中的调试行号不包含已隐藏的版本声明");
        w.stepOutAction->trigger();paused(7,1);
        w.runAction->trigger();finish();
        check(w.log->toPlainText().contains("合计为 28") && !w.modified,"运行到返回后继续执行");
        auto p=Project::create("断点测试",false);
        p.files[p.paths("源码").first()]=R"ecc(.版本 2
.全局变量 次数, 整数型
.数据类型 信息
.成员 值, 整数型
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 资料, 信息
资料.值 ＝ 7
次数 ＝ 2
检查 (资料.值 ＝ 0)
调试输出 (标准输入 (假))
暂停 ()
返回 (0)
)ecc";
        w.setProject(p,{});flush();
        w.runAction->trigger();paused(10,1);
        w.addWatch("资料.值");w.addWatch("次数");
        check(w.watches->topLevelItem(0)->text(1)=="7" && w.watches->topLevelItem(1)->text(1)=="2" &&
              w.log->toPlainText().contains("检查条件未成立"),"条件断点、成员和全局变量");
        bool input=false;
        QTimer answer;
        QObject::connect(&answer,&QTimer::timeout,&w,[&]{
            auto dialog=qobject_cast<QInputDialog*>(QApplication::activeModalWidget());
            if(dialog && dialog->objectName()=="consoleInput") {
                input=dialog->textEchoMode()==QLineEdit::Password;
                dialog->setTextValue("确认输入");dialog->accept();
            }
        });
        answer.start(10);w.runAction->trigger();paused(12,1);answer.stop();
        // Pausing on the explicit command also allows the program to be
        // stopped while it is blocked waiting for a debugger response.
        check(input && w.log->toPlainText().contains("确认输入"),"调试中的标准输入与暂停");
        w.stopAction->trigger();finish();
        check(w.log->toPlainText().contains("已停止"),"中止等待调试的子进程");
        p.files[p.paths("源码").first()]=R"ecc(.版本 2
.程序集 测试
.子程序 _启动子程序, 整数型
.局部变量 i, 整数型
.判断循环首 (真)
    i ＝ i ＋ 1
.判断循环尾 ()
)ecc";
        w.setProject(p,{});w.runAction->trigger();
        QElapsedTimer timer;timer.start();
        while(!w.pauseAction->isEnabled() && timer.elapsed()<15000) QTest::qWait(10);
        check(w.pauseAction->isEnabled(),"调试会话连接 "+w.log->toPlainText());
        w.pauseAction->trigger();timer.restart();
        while(!w.paused && timer.elapsed()<3000) QTest::qWait(10);
        check(w.paused,"发出中断请求后暂停循环");
        w.editor()->go(6);w.breakpointAction->trigger();
        w.runAction->trigger();paused(6,1);
        w.stopAction->trigger();finish();
    }
public:
    static void run() {
        QTemporaryDir temp;
        check(temp.isValid(),"创建临时工程");
        auto path=temp.filePath("问候.eproj");
        Project::read("examples/窗口问候/窗口问候.eproj").write(path);
        Designer pages({{"名称","窗口"},{"宽度",460},{"高度",340}});
        pages.resize(600,420);
        pages.show();flush();
        pages.add("选择夹",{40,40,260,204});
        pages.add("按钮",{60,72,80,30});
        check(pages.selected()["父组件"]=="选择夹1" && pages.selected()["左边"]==20 &&
              pages.selected()["顶边"]==32 && pages.selected()["所属子夹"]==0,"按相对坐标创建子组件");
        pages.select(0);pages.setPropertyValue("现行子夹",1);
        pages.add("编辑框",{60,72,80,30});
        check(pages.selected()["所属子夹"]==1,"添加组件到第二页");
        auto clickPage=[&](QPoint pos){QTest::mouseClick(pages.viewport(),Qt::LeftButton,Qt::NoModifier,pos);flush();};
        clickPage({95,121});
        check(pages.selected()["类型"]=="编辑框","第二页命中编辑框");
        clickPage({70,89});
        check(pages.selected()["现行子夹"]==0,"单击选择夹切页");
        clickPage({95,121});
        check(pages.selected()["类型"]=="按钮","切页后命中重叠的按钮");
        pages.select(0);
        pages.setPropertyValue("名称","容器");
        check(pages.data()["组件"].toArray().at(2).toObject()["父组件"]=="容器","更改父组件名称");
        pages.removeSelected();
        check(pages.data()["组件"].toArray().isEmpty(),"删除容器同时移除子组件");
        pages.undo();
        check(pages.data()["组件"].toArray().size()==3,"还原组件层级");
        auto sample=Project::create("嵌套",true);
        auto layout=pages.data();
        layout["程序集"]="窗口程序集1";layout["名称"]="_启动窗口";
        auto formPath=sample.paths("窗口").first();
        sample.files[formPath]=dump(layout);
        sample.files[sample.paths("源码").first()]=".版本 2\n.程序集 窗口程序集1\n";
        auto nested=encodeLegacy(sample,libraryPath());
        auto decoded=decodeLegacy(nested,libraryPath());
        auto children=json(decoded.files[decoded.paths("窗口").first()])["组件"].toArray();
        Hierarchy tree(children);
        check(tree.valid && tree.nodes.size()==3 && tree.nodes[1].parent==0 && tree.nodes[2].parent==0 &&
              tree.nodes[2].page==1 && tree.nodes[1].active && !tree.nodes[2].active &&
              encodeLegacy(decoded,libraryPath())==nested,"页号、父子关系和旧格式往返");
        pages.close();
        Workbench w;
        w.open(path);w.show();flush();
        check(w.editor() && w.docs->count()==2 && !w.palettePane->isVisible(),"启动与代码页");
        auto editor=w.editor();
        auto edit=editor->textEdit();
        check(editor->currentWidget()==edit && edit->hasFocus() && !w.modified,"整页编辑器");
        auto original=editor->source();
        auto doc=edit->document();
        auto point=[&](int line,bool end=false) {
            auto c=QTextCursor(doc->findBlockByNumber(line-1));
            if(end) c.movePosition(QTextCursor::EndOfBlock);
            return edit->cursorRect(c).bottomLeft()-QPoint(0,8);
        };
        auto ime=[&](Str value){
            QInputMethodEvent event;
            event.setCommitString(value);QApplication::sendEvent(edit,&event);flush();
        };
        // Single click, across a declaration and two statement lines.
        auto start=point(3);start.setX(6);
        auto stop=point(5,true);
        QTest::mousePress(edit->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        check(edit->textCursor().blockNumber()==2,"单击声明表格定位");
        QMouseEvent move(QEvent::MouseMove,stop,Qt::NoButton,Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(edit->viewport(),&move);
        QTest::mouseRelease(edit->viewport(),Qt::LeftButton,Qt::NoModifier,stop);
        auto selection=edit->textCursor().selectedText();
        check(selection.contains("_按钮1_被单击") && selection.contains("再问候一次"),"跨声明和多行语句拖选 "+selection);
        editor->transfer(1);
        check(QApplication::clipboard()->text().contains("生成问候语"),"复制多行");
        QApplication::clipboard()->setText("_按钮1_被单击\n标签1.标题 ＝ “表格编辑”\n按钮1.标题 ＝ “粘贴”");
        editor->transfer(2);
        check(w.modified && editor->source().contains("粘贴") && !editor->source().contains("生成问候语"),"多行粘贴");
        w.codeView(true);
        check(editor->source().contains("表格编辑") && editor->currentWidget()==edit,"切换时保留同一文档");
        editor->undo();
        check(editor->source()==original,"一次撤销整个粘贴");
        w.codeView(false);flush();
        QTest::mouseClick(edit->viewport(),Qt::LeftButton,Qt::NoModifier,start);
        QTest::keyClick(edit,Qt::Key_End);
        QInputMethodEvent composition("test",{});
        QApplication::sendEvent(edit,&composition);
        check(editor->source()==original,"中文输入法组词不改源码");
        ime("测试");
        check(editor->source().contains(".子程序 _按钮1_被单击测试"),"声明表格输入中文");
        w.sync();
        editor->undo();flush();
        w.sync();
        check(editor->source()==original && utf8(w.project.files.value(w.currentFile()))==original,"编译同步后撤销声明名称");
        editor->go(3);
        QTest::keyClick(edit,Qt::Key_Tab);
        editor->complete();flush();
        auto types=edit->findChild<QTreeWidget*>("completion");
        auto texts=types->findItems("文本型",Qt::MatchExactly);
        check(types->isVisible() && !texts.isEmpty() && editor->source()==original,"空声明列的类型补全");
        types->setCurrentItem(texts.first());
        QTest::keyClick(edit,Qt::Key_Return);
        check(editor->source().contains(".子程序 _按钮1_被单击, 文本型"),"选定补全后写入缺失列");
        editor->undo();flush();editor->go(3);QTest::keyClick(edit,Qt::Key_Tab);
        ime("整数型");
        check(editor->source().contains(".子程序 _按钮1_被单击, 整数型"),"Tab 编辑返回类型 "+editor->source());
        editor->undo();
        check(editor->source()==original,"一次撤销返回类型及自动补入的分隔符");
        editor->go(3);
        editor->toggleFold();flush();
        check(!doc->findBlockByNumber(3).isVisible() && editor->source()==original,"折叠子程序保留源文本");
        check(editor->search("再问候一次") && doc->findBlockByNumber(4).isVisible(),"查找自动展开");
        editor->go(3);
        editor->toggleFold();
        w.codeView(true);
        check(doc->findBlockByNumber(3).isVisible(),"源码模式显示所有折叠行");
        w.codeView(false);
        editor->unfoldAll();
        editor->go(5);
        QTest::keyClick(edit,Qt::Key_End);
        QTest::keyClick(edit,Qt::Key_Return);
        ime("标签1.");
        QTest::qWait(170);
        auto popup=edit->findChild<QTreeWidget*>("completion");
        check(popup && popup->isVisible() && !popup->findItems("标题",Qt::MatchExactly).isEmpty(),"对象成员自动补全");
        ime("bt");editor->complete();
        check(popup->currentItem() && popup->currentItem()->text(0)=="标题","属性按名称匹配");
        QTest::keyClick(edit,Qt::Key_Tab);
        check(edit->textCursor().block().text()=="标签1.标题","Tab 确认补全");
        ime(" ＝ scwhy");
        editor->complete();
        check(popup->isVisible() && popup->currentItem()->text(0)=="生成问候语","跨文件拼音补全");
        QTest::keyClick(edit,Qt::Key_Return);
        auto tip=edit->findChild<QLabel*>("signature");
        check(edit->textCursor().block().text()=="标签1.标题 ＝ 生成问候语 ()" && tip && tip->isVisible() && tip->text().contains("名字 文本型"),"函数补全与签名");
        QTest::keyClick(edit,Qt::Key_Escape);
        check(!tip->isVisible(),"关闭参数提示");
        auto queries=[&](const Str &s){return w.symbols.lookup(w.currentFile(),4,s,s.size(),true);};
        auto contains=[](const Suggestions &s,Str name){for(auto &e:s.entries) if(e.name==name) return true;return false;};
        check(contains(queries("编辑框1."),"加入文本") && !contains(queries("编辑框1."),"画点"),"对象类型过滤");
        check(contains(queries("编辑框1."),"获取焦点"),"通用窗口命令");
        check(contains(queries("#hs"),"红色"),"常量补全");
        check(contains(queries(".支持库 icon"),"iconv") && contains(queries(".支持库 农历"),"CnCalendar"),
              "支持库按文件名和库名补全");
        check(contains(queries("shengchengwenhouyu"),"生成问候语") &&
              contains(queries("chongdingyishuzu"),"重定义数组") &&
              contains(queries("zhongdingyi"),"重定义数组"),"全拼及多音字补全");
        check(contains(queries(".局部变量 a, wb"),"文本型") && !contains(queries(".参数 a, "),"按钮1"),"声明类型过滤");
        check(contains(queries(".jc"),"计次循环首"),"流程控制补全");
        check(queries("' 标签1.").entries.isEmpty() && queries("标签1.标题 ＝ “文").entries.isEmpty(),"字符串和注释内不补全");
        auto sig=queries("寻找文本 (到文本 (1), “，”, ").signature;
        check(sig.contains("第 3 个参数") && sig.contains("起始搜寻位置"),"嵌套调用参数 "+sig);
        auto line=edit->textCursor();
        line.movePosition(QTextCursor::PreviousCharacter,QTextCursor::MoveAnchor,3);edit->setTextCursor(line);
        editor->definition();flush();
        check(w.editor()!=editor && w.editor()->textEdit()->textCursor().block().text().contains(".子程序 生成问候语"),"跨文件转到定义");
        w.removePage(w.docs->currentIndex());flush();
        check(w.editor()==editor,"转到定义后关闭");
        for(int i=0;i<12 && editor->source()!=original;++i) editor->undo();
        check(editor->source()==original,"编辑后完整撤销");
        editor->go(5);QTest::keyClick(edit,Qt::Key_End);QTest::keyClick(edit,Qt::Key_Return);
        ime(".如果真 (真)");QTest::keyClick(edit,Qt::Key_Return);
        check(editor->source().contains(".如果真 (真)\n    \n.如果真结束"),"结构补全缩进");
        for(int i=0;i<6 && editor->source()!=original;++i) editor->undo();
        check(editor->source()==original,"结构补全撤销");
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
        w.project.add("资源","资源/测试图片.bmp",Bytes::fromHex("424d46000000000000003600000028000000020000000200000001001800000000001000000000000000000000000000000000000000ff0000ffffff00000000ff00ff000000"));
        auto choose=[&](bool confirm) {
            bool selected=false;
            auto button=w.props->findChild<QPushButton*>("edit_图片");
            check(button,"图片属性编辑入口");
            QTimer::singleShot(0,&w,[&]{
                auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!dialog) return;
                auto list=dialog->findChild<QListWidget*>("assetList");
                auto preview=dialog->findChild<QLabel*>("assetPreview");
                if(list && preview) for(int i=0;i<list->count();++i) {
                    if(list->item(i)->text()!="测试图片.bmp") continue;
                    list->setCurrentRow(i);
                    selected=preview->pixmap(Qt::ReturnByValue).size()==QSize(2,2);
                }
                if(confirm) dialog->accept();else dialog->reject();
            });
            button->click();flush();
            check(selected,"资源选择器预览");
        };
        choose(false);check(d->selected()["图片"].toString().isEmpty(),"取消资源选择");
        choose(true);check(d->selected()["图片"]=="资源/测试图片.bmp","绑定图片资源");
        d->undo();check(d->selected()["图片"].toString().isEmpty(),"撤销图片变更");
        d->redo();d->select(count);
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
        auto pic=json(restored.files[restored.paths("窗口").first()])["组件"].toArray().last().toObject()["图片"].toString();
        check(!pic.isEmpty() && restored.files.value(pic)==saved.files["资源/测试图片.bmp"],"保存按钮图片到旧格式");
        w.runArguments=QStringList{"--ecc-test","--click=按钮2","--read=标签1.标题"};
        w.runAction->trigger();
        QElapsedTimer timer;timer.start();
        while(w.stopAction->isEnabled() && timer.elapsed()<30000) QTest::qWait(15);
        auto log=w.log->toPlainText();
        check(log.contains("点到了") && log.contains("退出码 0"),"IDE 编译运行\n"+log);
        check(!w.modified,"启动程序不应改动源码");
        w.removePage(w.docs->currentIndex());
        check(w.designer(),"切换回设计页");
        w.designer()->add("选择列表框",{15,40,125,70});flush();
        auto listButton=w.props->findChild<QPushButton*>("edit_列表项目");
        check(listButton,"列表项目编辑按钮");
        bool edited=false;
        QTimer::singleShot(0,&w,[&]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) return;
            if(auto items=dialog->findChild<QPlainTextEdit*>("listEditor")) {
                items->setPlainText("苹果\n梨子\n西瓜");
                edited=true;
            }
            dialog->accept();
        });
        listButton->click();flush();
        check(edited && w.designer()->selected()["列表项目"].toArray().size()==3,"属性表编辑列表项目");
        w.designer()->undo();w.designer()->undo();
        w.designer()->select(count);
        w.goToEvent("鼠标左键被按下");flush();
        check(w.editor()->source().contains("_按钮2_鼠标左键被按下, 逻辑型\n.参数 横向位置, 整数型\n.参数 纵向位置, 整数型\n.参数 功能键状态, 整数型"),
            "生成事件参数与返回值");
        check(w.save(false),"保存事件声明");
        CompletionIndex index;
        index.reset(saved,{nativeLibrary("CnCalendar"),nativeLibrary("iext2")});
        Str prefix="取交节气时刻 (2024, #节气.";
        auto entries=index.lookup(saved.paths("源码").first(),3,prefix,prefix.size(),true);
        check(entries.entries.size()==24 && entries.signature.contains("节气序号"),"支持库枚举补全和签名");
        index.reset(saved,{nativeLibrary("RegEx"),nativeLibrary("DeelxRegEx")});
        index.update("查找.ecc",".程序集 示例\n.子程序 运行\n.局部变量 模式, 正则表达式DEELX\n.局部变量 正则, 正则表达式\n");
        auto regexQuery=[&](const Str &s){return index.lookup("查找.ecc",5,s,s.size(),true);};
        auto resultMethods=regexQuery("模式.搜索全部 (变量, )[1].");
        check(contains(resultMethods,"取匹配文本") && contains(resultMethods,"获取分组开始位置") &&
              !contains(resultMethods,"创建") && !contains(resultMethods,"复制构造"),"支持库对象返回数组的链式补全");
        check(regexQuery("正则.搜索 (文本, ").signature.contains("起始搜索位置 整数型 ＝ 1"),
              "按原版支持库显示非空默认值");
        check(contains(regexQuery("模式.创建 (文本, #正则常量.hl"),"忽略大小写"),"非连续枚举值补全");
        w.open(path);
        check(w.editor() && w.editor()->source().contains("点到了"),"重新打开工程");
        w.codeView(true);
        auto raw=w.editor()->textEdit();
        auto unchanged=w.editor()->source();
        auto pos=raw->textCursor();
        pos.movePosition(QTextCursor::Start);
        pos.movePosition(QTextCursor::NextBlock);
        pos.insertText(".支持库 iconv\n");
        QTest::qWait(475);
        check(contains(queries("编码转"),"编码转换") && w.dependencies.nativeTargets()==allPlatforms(),"即时加载支持库补全");
        w.editor()->undo();QTest::qWait(475);
        check(w.editor()->source()==unchanged && !contains(queries("编码转"),"编码转换"),"撤销支持库声明同步索引");
        check(w.save(false),"保存恢复后的引用");
        Dependencies::addNativeLibrary(w.project,"iext2");
        w.fillLibrary();
        auto groups=w.componentGroup;
        int ext=groups->findText("扩展界面支持库二");
        check(ext>0,"扩展支持库组件箱");
        groups->setCurrentIndex(ext);
        check(w.findChild<QToolButton*>("tool_超级按钮") && w.findChild<QToolButton*>("tool_分隔条"),
              "已移植的扩展组件可用");
        auto programData=w.program->topLevelItem(0);
        check(programData && programData->text(0)=="程序数据" &&
              !w.program->findItems("窗口程序集1",Qt::MatchRecursive|Qt::MatchExactly).isEmpty(),"程序数据树");
        auto book=Project::read("examples/通讯录/通讯录.eproj");
        auto bookPath=temp.filePath("设计器/通讯录.eproj");
        book.write(bookPath);
        w.open(bookPath);
        w.formView();flush();
        auto design=w.designer();
        check(design,"打开多窗口通讯录");
        auto editGrid=[&](const Str &key,int row,int col,const Str &text) {
            bool updated=false;
            QTimer::singleShot(0,&w,[&]{
                auto dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!dlg) return;
                auto table=dlg->findChild<QTableWidget*>("collectionTable");
                if(!table || !table->item(row,col)) {dlg->reject();return;}
                table->item(row,col)->setText(text);
                updated=true;
                auto box=dlg->findChild<QDialogButtonBox*>();
                for(auto b:box->buttons()) if(box->buttonRole(b)==QDialogButtonBox::AcceptRole) {b->click();return;}
                dlg->reject();
            });
            auto button=w.props->findChild<QPushButton*>("edit_"+key);
            check(button,"缺少项目编辑入口 "+key);
            button->click();flush();
            check(updated,"编辑组件选项 "+key);
        };
        design->select(-1);
        editGrid("菜单",1,0,"显示名片");
        check(design->data()["组件"].toArray().at(1).toObject()["标题"]=="显示名片","编辑菜单标题");
        design->select(6);
        editGrid("项目",2,0,"产品组");
        check(design->selected()["项目"].toArray().at(2).toObject()["文本"]=="产品组","编辑树型框层次项目");
        design->undo();design->select(6);
        check(design->selected()["项目"].toArray().at(2).toObject()["文本"]=="设计组","撤销项目编辑");
        design->redo();design->select(7);
        editGrid("报表列",1,1,"124");
        editGrid("报表列",1,0,"部门");
        check(w.save(false),"保存扩展控件");
        auto updated=decodeLegacy(encodeLegacy(Project::read(bookPath),{}),{});
        auto controls=json(updated.files[updated.paths("窗口").first()])["组件"].toArray();
        check(controls.at(1).toObject()["标题"]=="显示名片" &&
            controls.at(6).toObject()["项目"].toArray().at(2).toObject()["文本"]=="产品组" &&
            controls.at(7).toObject()["报表列"].toArray().at(1).toObject()["标题"]=="部门","菜单和扩展组件保存后回写 .e");
        auto module=Project::create("测试模块",false);
        module.index["类型"]="易模块";
        module.files[module.paths("源码").first()]=".版本 2\n.程序集 库\n.子程序 来自模块, 整数型, 公开\n.参数 测试参数, 整数型\n返回 (测试参数 + 5)\n";
        auto actual=temp.filePath("已找到.ec");
        saveFile(actual,encodeLegacy(module,{}));
        auto client=Project::create("调用模块",false);
        client.files[client.paths("源码").first()]=".版本 2\n.程序集 测试\n.子程序 _启动子程序, 整数型\n调试输出 (来自模块 (8))\n返回 (0)\n";
        client.index["模块"]=List{"缺失.ec"};
        auto testPath=temp.filePath("独立程序/调用模块.eproj");client.write(testPath);
        bool shown=false,chooser=false;
        QTimer watchdog;
        watchdog.setInterval(2500);
        QObject::connect(&watchdog,&QTimer::timeout,&w,[&]{
            if(auto dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget())) {
                qWarning()<<"意外弹窗"<<dlg->windowTitle();
                if(auto msg=qobject_cast<QMessageBox*>(dlg)) qWarning()<<msg->text();
                dlg->reject();
            }
        });
        watchdog.start();
        QTimer::singleShot(0,&w,[&]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) return;
            auto items=dialog->findChild<QTreeWidget*>("references");
            auto button=dialog->findChild<QPushButton*>("locate");
            shown=items && items->currentItem() && items->currentItem()->text(3).contains("缺失.ec") && button && button->isEnabled();
            if(shown) {
                QTimer::singleShot(30,&w,[&]{
                    auto modal=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                    if(auto picker=qobject_cast<QFileDialog*>(modal)) {
                        chooser=true;
                        picker->setDirectory(temp.path());
                        picker->selectFile(actual);
                        if(auto edit=picker->findChild<QLineEdit*>("fileNameEdit")) edit->setText(actual);
                        modal->accept();
                    } else if(modal) modal->reject();
                });
                button->click();
            }
            dialog->accept();
        });
        w.open(testPath);flush();
        check(shown && chooser && w.dependencies.problems().isEmpty() && w.modified,Str("缺失模块定位对话框 %1 %2 %3 ").arg(shown).arg(chooser).arg(w.modified)+w.dependencies.problems().join(" "));
        check(contains(queries("来自"),"来自模块"),"已定位的模块导出命令参与补全");
        check(w.save(false),"保存模块路径");
        w.open(testPath);flush();
        check(!w.modified && w.dependencies.problems().isEmpty(),"重新打开后记住模块位置");
        w.runAction->trigger();timer.restart();
        while(w.stopAction->isEnabled() && timer.elapsed()<30000) QTest::qWait(15);
        log=w.log->toPlainText();
        check(log.contains("13") && log.contains("退出码 0"),"IDE 编译时保留相对模块路径\n"+log);
        auto broken=Project::read(testPath);
        broken.add("支持库","支持库/依赖.elib",dump({{"名称","缺少的支持库"}}));
        broken.write(testPath,true);
        bool libPrompt=false;
        QTimer::singleShot(0,&w,[&]{
            auto dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!dialog) return;
            auto items=dialog->findChild<QTreeWidget*>("references");
            libPrompt=items && items->currentItem() && items->currentItem()->text(3).contains("缺少的支持库.fne");
            dialog->reject();
        });
        w.open(testPath);flush();
        check(libPrompt && w.editor() && !w.modified && !w.dependencies.problems().isEmpty(),"缺少支持库时允许继续编辑");
        debugger(w);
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
