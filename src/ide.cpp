#include "workbench.hpp"
#include "platform/arguments.hpp"
#include "platform/display.hpp"
#include <cstdio>
int main(int argc,char **argv) {
    e::configureDisplay();
    e::ide::Application app(argc,argv);
    app.setApplicationName("易语言");
    e::ide::classicStyle(app);
    try {
        e::ide::Workbench window;
        auto args=e::applicationArguments().mid(1);
        bool preview=args.removeAll("--preview");
        bool form=args.removeAll("--form");
        bool plain=args.removeAll("--source");
        bool project=args.removeAll("--project");
        if(!args.isEmpty()) {
            if(preview) window.open(args.first(),false);
            else app.requestFile(args.first());
        }
        if(!preview) app.acceptFiles(&window);
        if(form) window.formView();
        if(plain) window.codeView(true);
        if(project) window.findChild<QTabWidget*>("workspace")->setCurrentIndex(1);
        if(preview) window.resize(1320,800);
        window.show();
        if(preview) {
            QApplication::processEvents();
            QByteArray png;QBuffer buf(&png);buf.open(QIODevice::WriteOnly);
            window.grab().save(&buf,"PNG");
            std::puts(png.toBase64().constData());
            return 0;
        }
        return app.exec();
    } catch(const std::exception &e) {
        std::fprintf(stderr,"%s\n",e.what());return 1;
    }
}
