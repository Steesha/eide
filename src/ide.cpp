#include "workbench.hpp"
#include "platform/arguments.hpp"
#include "platform/display.hpp"
#include <cstdio>
int main(int argc, char **argv) {
    e::configureDisplay();
    e::ide::Application app(argc, argv);
    app.setApplicationName("易语言");
    e::ide::classicStyle(app);
    try {
        e::ide::Workbench window;
        auto args = e::applicationArguments().mid(1);
        bool preview = args.removeAll("--preview");
        bool form = args.removeAll("--form");
        bool plain = args.removeAll("--source");
        bool project = args.removeAll("--project");
        const bool mcpWrite = args.removeAll("--mcp-write");
        const int mcp = args.indexOf("--mcp");
        QString connection;
        if (mcp >= 0) {
            args.removeAt(mcp);
            e::require(mcp < args.size(), "--mcp 需要连接名");
            connection = args.takeAt(mcp);
            e::require(!connection.isEmpty() && args.size() == 1 && !preview, "--mcp 需要指定一个共享工程");
        } else
            e::require(!mcpWrite, "--mcp-write 需要 --mcp 连接名");
        if (!args.isEmpty()) {
            if (preview || mcp >= 0)
                window.open(args.first(), false, false);
            else
                app.requestFile(args.first());
        }
        if (!preview)
            app.acceptFiles(&window);
        if (mcp >= 0)
            window.shareMcp(connection, mcpWrite);
        if (form)
            window.formView();
        if (plain)
            window.codeView(true);
        if (project)
            window.findChild<QTabWidget *>("workspace")->setCurrentIndex(1);
        if (preview)
            window.resize(1320, 800);
        window.show();
        if (preview) {
            QApplication::processEvents();
            QByteArray png;
            QBuffer buf(&png);
            buf.open(QIODevice::WriteOnly);
            window.grab().save(&buf, "PNG");
            std::puts(png.toBase64().constData());
            return 0;
        }
        return app.exec();
    } catch (const std::exception &e) {
        std::fprintf(stderr, "%s\n", e.what());
        return 1;
    }
}
