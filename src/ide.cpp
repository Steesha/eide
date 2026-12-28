#include "workbench.hpp"
#include <cstdio>
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    app.setApplicationName("易语言");
    e::ide::classicStyle(app);
    try {
        e::ide::Workbench window;
        auto args=app.arguments().mid(1);
        bool preview=args.removeAll("--preview");
        bool form=args.removeAll("--form");
        bool plain=args.removeAll("--source");
        bool project=args.removeAll("--project");
        if(!args.isEmpty()) window.open(args.first(),!preview);
        else window.loadExample();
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
