#pragma once
#include "classic.hpp"
#include "dependencies.hpp"
#include <QLocalServer>
#include <QLocalSocket>

namespace e::ide {
class Workbench:public QMainWindow {
    Project project;
    CompletionIndex symbols;
    Dependencies dependencies;
    QLabel *platforms=nullptr;
    Str path;
    bool modified=false;
    QTabWidget *left=nullptr,*docs=nullptr,*bottom=nullptr;
    QTreeWidget *program=nullptr,*libraries=nullptr;
    QTableWidget *props=nullptr;
    QComboBox *objects=nullptr,*events=nullptr,*files=nullptr,*procedures=nullptr;
    QPlainTextEdit *hint=nullptr,*log=nullptr,*searchResult=nullptr;
    QWidget *palettePane=nullptr,*leftPane=nullptr,*outputPane=nullptr;
    QButtonGroup *tools=nullptr;
    QComboBox *componentGroup=nullptr;
    QGridLayout *toolGrid=nullptr;
    void refreshPalette(const QVector<Library> &libs);
    void showTools(int index);
    QAction *sourceView=nullptr,*showLeft=nullptr,*showBottom=nullptr,*showPalette=nullptr;
    QAction *runAction=nullptr,*stopAction=nullptr,*checkAction=nullptr,*buildAction=nullptr;
    QAction *stepIntoAction=nullptr,*stepOverAction=nullptr,*stepOutAction=nullptr,*pauseAction=nullptr;
    QAction *breakpointAction=nullptr;
    QLocalServer debugServer;
    QPointer<QLocalSocket> debugSocket;
    QMap<Str,QSet<int>> breakpoints;
    Str debugMode="run";
    bool paused=false;
    QTreeWidget *calls=nullptr,*variables=nullptr,*watches=nullptr;
    List frames,sharedVariables;
    int selectedFrame=0;
    void createDebugPanes();
    void listenForDebugger();
    void disconnectDebugger();
    void onDebugMessage();
    void debugCommand(const Str &command);
    void sendDebug(Json message);
    void updateBreakpoints();
    void showFrame(int index);
    void updateWatches();
    void addWatch(const Str &name);
    void debugActions(bool idle);
    QProcess process;
    std::unique_ptr<BuildDirectory> buildDir;
    Str executable;
    QStringList runArguments,declaredLibraries;
    bool launching=false,stopping=false;
    QTimer reindex;
    QMap<Str,Editor*> editors;
    QMap<Str,Designer*> designers;
    Str currentFile() const;
    Editor *editor() const;
    Designer *designer() const;
    void createActions();
    void createPanes();
    void setupPalette(QVBoxLayout *);
    void setupProperties();
    void setProject(Project p,const Str &name);
    void fillLibrary();
    void refreshIndex();
    void refreshProps();
    void activePage();
    void goToEvent(const Str &event);
    void updateTitle();
    void dirty();
    void sync(bool commit=true);
    void removePage(int i);
    void newProject();
    void addSource(bool form);
    void addResource();
    void chooseResource(const Str &key);
    void chooseFont();
    void addLibrary();
    void addModule();
    bool manageDependencies(bool missingOnly=false);
    void refreshPlatforms();
    void newProcedure();
    void findText(bool all);
    void exportOriginal();
    void showInfo(const Str &s,bool output=false);
    void showError(const Str &s);
    void guarded(const std::function<void()> &fn);
    void step(bool compileAndRun,bool checkOnly);
    void processOutput();
    void processFinished(int result,QProcess::ExitStatus status);
    void stop();
    bool save(bool choose);
    bool canClose();
    void closeEvent(QCloseEvent *) override;
    void dragEnterEvent(QDragEnterEvent *) override;
    void dropEvent(QDropEvent *) override;
public:
    Workbench();
    ~Workbench() override;
    void open(const Str &file,bool prompt=true);
    void activate(const Str &file,int line=0);
    void codeView(bool plain=false);
    void formView();
    void loadExample();
    friend class UiTest;
};
} // namespace e::ide
