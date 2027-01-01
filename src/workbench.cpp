#include "workbench.hpp"

namespace e::ide {
bool Application::event(QEvent *event) {
    if (event->type() == QEvent::FileOpen) {
        auto url = static_cast<QFileOpenEvent *>(event)->url();
        if (url.isLocalFile()) {
            requestFile(url.toLocalFile());
            return true;
        }
    }
    return QApplication::event(event);
}
void Application::acceptFiles(Workbench *w) {
    target = w;
    drain();
}
void Application::requestFile(const Str &file) {
    if (file.isEmpty())
        return;
    auto path = QFileInfo(file).absoluteFilePath();
    if (!pending.contains(path))
        pending.append(path);
    drain();
}
void Application::drain() {
    if (!target || opening || pending.isEmpty())
        return;
    if (auto modal = activeModalWidget(); modal && modal->objectName() == "projectProgress") {
        QTimer::singleShot(100, this, [this] { drain(); });
        return;
    }
    QScopedValueRollback<bool> guard(opening, true);
    while (target && !pending.isEmpty()) {
        auto file = pending.takeFirst();
        auto &w = *target;
        w.guarded([&] { w.focusOrOpen(file); });
        if (w.isMinimized())
            w.showNormal();
        w.raise();
        w.activateWindow();
    }
}

Workbench::Workbench() {
    setObjectName("workbench");
    setWindowIcon(art().strip(619, 0));
    setAcceptDrops(true);
    QSize initial(1250, 815);
#ifdef Q_OS_WIN
    if (auto display = screen()) {
        // availableGeometry excludes the taskbar, but includes the title
        // bar and resize borders around the client area passed to resize().
        const auto title = style()->pixelMetric(QStyle::PM_TitleBarHeight, nullptr, this);
        initial = initial.boundedTo(display->availableGeometry().size() - QSize(32, 32 + title));
    }
#endif
    resize(initial);
    menuBar()->setNativeMenuBar(false);
    symbols.settings = EditorSettings::load();
    createActions();
    createPanes();
    debugActions(true);
    platforms = new QLabel;
    platforms->setObjectName("targets");
    statusBar()->addPermanentWidget(platforms);
    statusBar()->setSizeGripEnabled(true);
    reindex.setSingleShot(true);
    reindex.setInterval(200);
    auto scanError = [this](const Str &message) {
        platforms->setText("依赖声明需要修正");
        platforms->setToolTip(message);
    };
    // Refresh local symbols promptly while a single worker follows the
    // external module graph. An old result must not replace the index of a
    // different project, a different target or a newer edit.
    auto scan = [this] {
        // Coalesce edits made during a long module scan. Once the current
        // result arrives, process the newest snapshot without another debounce.
        if (dependencyScan.valid()) {
            scanPending = true;
            return;
        }
        scanPending = false;
        scanRevision = revision;
        dependencyScan =
            std::async(std::launch::async, [p = project, target = buildTarget, previous = dependencies] {
                DependencyUpdate update;
                auto next = Dependencies::inspect(p, target);
                bool changed = next.declaredLibraries != previous.declaredLibraries ||
                               next.modules.size() != previous.modules.size();
                for (int i = 0; !changed && i < next.modules.size(); ++i) {
                    const auto &a = next.modules.at(i), &b = previous.modules.at(i);
                    changed = a.path != b.path || a.project.index != b.project.index ||
                              a.project.files != b.project.files;
                }
                if (changed)
                    update.library =
                        std::make_unique<PreparedLibrary>(prepareLibrary(p, target, {}, &next));
                else
                    update.dependencies = std::move(next);
                return update;
            });
        scanFinished.start();
    };
    scanFinished.setInterval(25);
    connect(&scanFinished, &QTimer::timeout, this, [this, scan, scanError] {
        if (dependencyScan.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        scanFinished.stop();
        try {
            auto next = dependencyScan.get();
            if (scanRevision == revision && next.library) {
                fillLibrary(next.library.get());
                for (auto editor : editors)
                    editor->refreshColors();
                refreshIndex();
            } else if (scanRevision == revision) {
                dependencies = std::move(next.dependencies);
                refreshPlatforms();
            }
        } catch (const std::exception &e) {
            if (scanRevision == revision)
                scanError(Str::fromUtf8(e.what()));
        }
        if (scanPending && projectOpen && !reindex.isActive()) {
            try {
                scan();
            } catch (const std::exception &e) {
                scanError(Str::fromUtf8(e.what()));
            }
        }
    });
    connect(&reindex, &QTimer::timeout, this, [this, scan, scanError] {
        try {
            sync(false);
            refreshIndex();
            scan();
        } catch (const std::exception &e) {
            scanError(Str::fromUtf8(e.what()));
        }
    });
    process.setProcessChannelMode(QProcess::MergedChannels);
    connect(&process, &QProcess::started, this, [this] {
        outputDecoder.reset(QTextCodec::codecForName("UTF-8")->makeDecoder());
        auto cursor = log->textCursor();
        cursor.movePosition(QTextCursor::End);
        if (!cursor.block().text().isEmpty())
            cursor.insertBlock();
        log->setTextCursor(cursor);
    });
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] { processOutput(); });
    connect(&process, qOverload<int, QProcess::ExitStatus>(&QProcess::finished), this,
            &Workbench::processFinished);
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError code) {
        if (code == QProcess::FailedToStart) {
            showError(process.errorString());
            processFinished(-1, QProcess::CrashExit);
        }
    });
    clearProject();
    qApp->installEventFilter(this);
}
Workbench::~Workbench() {
    stopMcp();
    qApp->removeEventFilter(this);
    stop();
    if (process.state() != QProcess::NotRunning)
        process.waitForFinished(2000);
    disconnectDebugger();
}

void Workbench::guarded(const std::function<void()> &fn) {
    try {
        fn();
    } catch (const std::exception &e) {
        showError(Str::fromUtf8(e.what()));
    }
}
void Workbench::showInfo(const Str &s, bool output) {
    showBottom->setChecked(true);
    outputPane->show();
    auto page = output ? log : hint;
    if (output)
        log->appendPlainText(s);
    else
        hint->setPlainText(s);
    bottom->setCurrentWidget(page);
}
void Workbench::showError(const Str &s) {
    showInfo("错误  " + s, true);
    QApplication::beep();
}
} // namespace e::ide
