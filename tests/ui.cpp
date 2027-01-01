#include "ui/suite.hpp"
#include "platform/display.hpp"
#include <cstdio>

namespace e::ide {
void UiTest::snapshot(const Str &name, QWidget *widget) {
    if (qEnvironmentVariable("ECC_SHOW_INPUT") != name)
        return;
    QByteArray png;
    QBuffer buffer(&png);
    buffer.open(QIODevice::WriteOnly);
    widget->grab().save(&buffer, "PNG");
    std::puts(png.toBase64().constData());
    std::fflush(stdout);
}

Suggestions UiTest::suggestions(Workbench &w, const Str &s) {
    return w.symbols.lookup(w.currentFile(), 4, s, s.size(), true);
}

bool UiTest::hasSuggestion(const Suggestions &s, const Str &name) {
    for (auto &e : s.entries)
        if (e.name == name)
            return true;
    return false;
}

void UiTest::run() {
    delayedImageRelease();
    longTextConstants();
    builtinNavigation();
    originalFolds();
    extensionPreview();
    QTemporaryDir temp;
    check(temp.isValid(), "创建临时工程");
    auto path = temp.filePath("问候.eproj");
    Project::read("examples/窗口问候/窗口问候.eproj").write(path);
    nestedControls();
    shortcutProfiles(path);
    projectLifecycle(path, temp.path());
    unitNavigation();
    mouseNavigation(path);
    rangeProperties();
    dataSourceProperties();
    sourceModuleNavigation();
    {
        QTemporaryDir temp;
        const auto input = temp.filePath("易模块源码.e");
        saveFile(input, encodeLegacy(Project::createModule("测试模块"), {}, LegacyFormat::Program));
        buildModule(input);
    }
    libraryNavigation();
    supportProject();
    searches(path);
    Workbench w;
    openEvents(w, temp, path);
    editProgram(w);
    editForm(w, path);
    reopenProgram(w, path);
    editCollections(w, temp);
    missingModules(w, temp);
    debugger(w);
    w.close();
}
} // namespace e::ide

int main(int argc, char **argv) {
    e::configureDisplay();
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    e::ide::Application app(argc, argv);
    e::ide::classicStyle(app);
    try {
        auto args = app.arguments();
        if (args.size() == 2 && args[1] == "--scaled-tables")
            e::ide::UiTest::scaledTables();
        else if ((args.size() == 4 || (args.size() == 6 && args[4] == "--module")) && args[1] == "--f5")
            e::ide::UiTest::runProject(args[2], args[3], args.value(5));
        else if (args.size() == 3 && args[1] == "--f7-module")
            e::ide::UiTest::buildModule(args[2]);
        else if (args.size() == 3 && (args[1] == "--cmake-win32" || args[1] == "--cmake-win64"))
            e::ide::UiTest::cmakeWindows(args[2], args[1].mid(8));
        else if (args.size() == 3 && args[1] == "--cmake")
            e::ide::UiTest::cmakeProject(args[2]);
        else if (args.size() == 3 && args[1] == "--installed-kit")
            e::ide::UiTest::installedKit(args[2]);
        else if (args.size() == 3 && (args[1] == "--open-only" || args[1] == "--open-prompt"))
            e::ide::UiTest::openOnly(args[2], args[1] == "--open-prompt");
        else {
            e::ide::UiTest::run();
            std::puts("窗口设计、表格、事件、编译运行通过");
        }
        return 0;
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
