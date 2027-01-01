#pragma once
#include "workbench.hpp"
#include <QtTest/QTest>

namespace e::ide {
class UiTest {
    static void check(bool value, const Str &msg) { require(value, "界面测试失败  " + msg); }
    static void flush() {
        QApplication::sendPostedEvents();
        QApplication::processEvents();
    }
    class LibraryBrowser;
    static void extensionPreview();
    static void inputLanguage(const CompletionIndex &symbols, const Str &file);
    static void snapshot(const Str &name, QWidget *widget);
    static void inheritedCompletion();
    static void conditionalLibraryDialog();
    static void languageExtensions();
    static void conditionalInput();
    static void signatureTable();
    static void flowDrawing(CompletionIndex symbols, const Str &file);
    static void dragToEnd(QScrollBar *bar);
    static void scrollProjection(CompletionIndex symbols, const Str &file);
    static void classicInput(CompletionIndex symbols, const Str &file);
    static void projectLifecycle(const Str &path, const Str &folder);
    static void unitNavigation();
    static void horizontalNavigation();
    static void mouseNavigation(const Str &path);
    static void rangeProperties();
    static void dataSourceProperties();
    static void builtinNavigation();
    static void sourceModuleNavigation();
    static void libraryNavigation();
    static void supportProject();
    static void searches(const Str &path);
    static void shortcutProfiles(const Str &path);
    static void debugger(Workbench &w);
    static void nestedControls();
    static void openEvents(Workbench &w, const QTemporaryDir &temp, const Str &path);
    static void editProgram(Workbench &w);
    static void editForm(Workbench &w, const Str &path);
    static void completionScopes(const Project &saved);
    static void reopenProgram(Workbench &w, const Str &path);
    static void editCollections(Workbench &w, const QTemporaryDir &temp);
    static void missingModules(Workbench &w, const QTemporaryDir &temp);
    static Suggestions suggestions(Workbench &w, const Str &s);
    static bool hasSuggestion(const Suggestions &s, const Str &name);

public:
    static void scaledTables();
    static void cmakeProject(const Str &generator);
    static void cmakeWindows(const Str &path, const Str &target);
    static void buildModule(const Str &path);
    static void runProject(const Str &platform, const Str &path, const Str &module = {});
    static void installedKit(const Str &path);
    static void openOnly(const Str &path, bool prompt);
    static void longTextConstants();
    static void originalFolds();
    static void delayedImageRelease();
    static void run();
};
} // namespace e::ide
