#pragma once
#include "classic.hpp"
#include "dependencies.hpp"
#include "support.hpp"
#include "preprocessor.hpp"
#include <QLocalServer>
#include <QLocalSocket>
#include <future>

namespace e::ide {
class McpBridge;
struct Sharing;
class Workbench : public QMainWindow {
    Project project;
    CompletionIndex symbols;
    Dependencies dependencies;
    MacroTarget buildTarget = MacroTarget::host();
    QMenu *targetMenu = nullptr;
    QLabel *platforms = nullptr;
    Str path;
    bool modified = false, projectOpen = false;
    QActionGroup *projectActions = nullptr;
    QTabWidget *left = nullptr, *docs = nullptr, *bottom = nullptr;
    QTreeWidget *program = nullptr, *libraries = nullptr;
    QTableWidget *props = nullptr;
    QComboBox *objects = nullptr, *events = nullptr, *files = nullptr, *procedures = nullptr;
    QPlainTextEdit *hint = nullptr, *log = nullptr;
    QListWidget *results[2]{}, *clips = nullptr;
    struct Search {
        Str term, replacement;
        bool exact = false, word = false, all = false;
        int output = 0;
    } search;
    QPointer<QDialog> searchPanel;
    QWidget *palettePane = nullptr, *leftPane = nullptr, *outputPane = nullptr;
    QButtonGroup *tools = nullptr;
    QComboBox *componentGroup = nullptr;
    QGridLayout *toolGrid = nullptr;
    void refreshPalette(const QVector<Library> &libs);
    void showTools(int index);
    QAction *sourceView = nullptr, *showLeft = nullptr, *showBottom = nullptr, *showPalette = nullptr;
    QAction *runAction = nullptr, *stopAction = nullptr, *checkAction = nullptr, *buildAction = nullptr;
    QAction *stepIntoAction = nullptr, *stepOverAction = nullptr, *stepOutAction = nullptr,
            *pauseAction = nullptr;
    QAction *breakpointAction = nullptr;
    QAction *deleteLineAction = nullptr, *runToAction = nullptr, *executionAction = nullptr;
    QAction *previewAction = nullptr, *topAction = nullptr;
    struct Shortcut {
        QAction *action;
        QList<QKeySequence> classic, previous;
    };
    QVector<Shortcut> shortcuts;
    void applyShortcuts();
    void chooseBookmark();
    void findLibrarySymbol();
    void quickHelp();
    void insertFileName();
    void printSource();
    void runToCursor();
    void editCondition();
    bool checkCondition(const Json &top);
    struct Visit {
        Str file;
        Editor::Location location;
    };
    QVector<Visit> history;
    QLocalServer debugServer;
    McpBridge *mcpBridge = nullptr;
    void mcpSettings();
    void mcpHelp();
    Sharing activeMcp() const;
    void configureMcp(const Sharing &share);
    void restoreMcp();
    void stopMcp();
    void mcpSaved();
    QPointer<QLocalSocket> debugSocket;
    QMap<Str, QSet<int>> breakpoints;
    QMap<Str, QMap<int, Str>> conditions;
    QMap<Str, QList<int>> savedBookmarks;
    Str runToFile;
    int runToLine = 0;
    Str debugMode = "run";
    bool paused = false;
    QTreeWidget *calls = nullptr, *variables = nullptr, *watches = nullptr;
    List frames, sharedVariables;
    int selectedFrame = 0;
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
    enum class CMakeTask { Idle, Configure, Check, Build, Run };
    struct CMakeState {
        Str tool, source, build, target, config = "Debug", generator;
        QMap<Str, Str> targets, entries;
        CMakeTask task = CMakeTask::Idle;
        bool configured = false, configuring = false, explicitTarget = false;
        int outputStart = 0;
        Str pendingOutput;
        QStringList pendingConfigure;
    } cmake;
    QMenu *cmakeMenu = nullptr;
    QAction *useCMake = nullptr;
    void createCMakeMenu(QMenu *);
    void resetCMake();
    void changeBuildTarget(const MacroTarget &target);
    void cmakeSettings();
    void cmakeStart(CMakeTask task);
    void cmakeBuild();
    bool cmakeFinished(int result, QProcess::ExitStatus status);
    QProcess process;
    std::unique_ptr<QTextDecoder> outputDecoder;
    struct RemoveBuild {
        void operator()(BuildDirectory *dir) const;
    };
    std::unique_ptr<BuildDirectory, RemoveBuild> buildDir;
    Str executable;
    QStringList runArguments;
    bool launching = false, stopping = false;
    QTimer reindex, scanFinished;
    bool scanPending = false;
    quint64 revision = 0, scanRevision = 0;
    QMap<Str, Editor *> editors;
    QMap<Str, Designer *> designers;
    // External tabs never enter the project editor map used by save, search
    // and debugging. Retain their origin for Ctrl+J even after closing a tab.
    struct LibraryPage;
    QMap<Str, LibraryPage *> libraryPages;
    QMap<Str, Str> libraryOrigins, libraryProjects;
    QMap<QTreeWidgetItem *, Symbol> libraryCommands;
    QList<QAction *> writingActions;
    void linkEditor(Editor *page);
    void navigate(const Symbol &symbol);
    void openImplementation(const Str &file, const Str &library, int line, const Str &entry,
                            const Symbol *target = nullptr);
    CompletionIndex librarySymbols(const Str &file, const Str &library, const Str &entry, Str &text) const;
    void refreshLibraryPages(bool reload = false);
    void refreshSupport();
    CompletionIndex &activeSymbols();
    Str currentFile() const;
    Editor *editorFor(const Str &file) const;
    Editor *editor() const;
    Designer *designer() const;
    void createActions();
    QAction *addCommand(QMenu *menu, const Str &label, int icon, const QKeySequence &key,
                        std::function<void()> fn);
    QAction *bindOriginal(QAction *action, std::initializer_list<Str> keys);
    QAction *editorCommand(QMenu *menu, const Str &name, const Str &key, Editor::Action op);
    QList<QList<QAction *>> fileCommands(QMenu *file);
    QList<QList<QAction *>> editCommands(QMenu *edit);
    void viewCommands(QMenu *view);
    void insertCommands(QMenu *insert, QMenu *data);
    void runCommands(QMenu *run);
    void buildCommands(QMenu *build);
    QAction *toolCommands(QMenu *options, QMenu *windows, QMenu *help);
    void createToolbars(QList<QList<QAction *>> groups, QAction *about);
    void macroSettings();
    void editorSettings();
    void createPanes();
    void setupPalette(QVBoxLayout *);
    void setupProperties();
    struct PreparedLibrary {
        Dependencies dependencies;
        CompletionIndex symbols;
        QVector<QVector<Symbol>> exports;
        Str error;
    };
    struct DependencyUpdate {
        Dependencies dependencies;
        std::unique_ptr<PreparedLibrary> library;
    };
    std::future<DependencyUpdate> dependencyScan;
    static PreparedLibrary prepareLibrary(const Project &p, const MacroTarget &target,
                                          std::function<void()> indexing = {},
                                          const Dependencies *resolved = nullptr);
    void setProject(Project p, Str file, PreparedLibrary *prepared = nullptr);
    bool runnable() const { return projectOpen && !isSupport(project); }
    bool buildsProgram() const { return runnable() && project.index["类型"] != "易模块"; }
    void clearProject();
    void closeProject();
    void openFirstPage();
    bool focusOrOpen(const Str &file);
    void fillLibrary(PreparedLibrary *prepared = nullptr);
    void refreshIndex();
    void refreshProps();
    void activePage();
    void updateNavigation(bool rebuild = true);
    std::optional<Symbol> sourceUnit(const Str &name, bool opening = false) const;
    void goToEvent(const Str &event);
    void updateTitle();
    void dirty();
    void sync(bool commit = true, const Str &only = {});
    void removePage(int i);
    void newProject();
    void addSource(bool form);
    void addResource();
    void chooseResource(const Str &key);
    void chooseFont();
    static bool sourceReference(const Dependency &d) {
        return d.kind == DependencyKind::Library && d.key.startsWith("@support/");
    }
    void addLibrary(bool sourceOnly = false);
    void addModule();
    bool manageDependencies(bool missingOnly = false, const Str &referenceKey = {});
    void refreshPlatforms();
    void newProcedure();
    void newClass();
    void overrideMethod();
    void findText(bool all, bool replace = false);
    void findNext(bool backward = false, bool replace = false);
    int findAll(bool replace = false);
    void setupSearchPages();
    void rememberCopy(const Str &value);
    void rememberPosition();
    void returnToPosition();
    void exportOriginal(LegacyFormat format = LegacyFormat::Preserve);
    void showInfo(const Str &s, bool output = false);
    void showError(const Str &s);
    void guarded(const std::function<void()> &fn);
    void step(bool compileAndRun, bool checkOnly);
    void processOutput();
    void processFinished(int result, QProcess::ExitStatus status);
    void stop();
    bool canSaveSingleSource() const;
    bool save(bool choose);
    bool canClose();
    void closeEvent(QCloseEvent *) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

public:
    Workbench();
    ~Workbench() override;
    bool open(const Str &file, bool prompt = true, bool restoreShare = true);
    void shareMcp(const Str &name, bool writable);
    void activate(const Str &file, int line = 0);
    void codeView(bool plain = false);
    void formView();
    friend class UiTest;
    friend class McpBridge;
    friend class McpTest;
    friend class Application;
};

// macOS can deliver a file request before the first window is ready or
// while an earlier request is still waiting for a save/dependency dialog.
class Application final : public QApplication {
    QPointer<Workbench> target;
    QStringList pending;
    bool opening = false;
    void drain();

protected:
    bool event(QEvent *e) override;

public:
    using QApplication::QApplication;
    void acceptFiles(Workbench *w);
    void requestFile(const Str &path);
};
} // namespace e::ide
