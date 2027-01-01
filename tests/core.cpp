#include "core/suite.hpp"
#include <QCoreApplication>
#include <QTextStream>

namespace {
struct Suite {
    const char *name;
    void (*run)();
};
constexpr Suite suites[]{
    {"language", e::tests::languageTests}, {"project", e::tests::projectTests},
    {"modules", e::tests::moduleTests},    {"macros", e::tests::macroTests},
    {"foreign", e::tests::foreignTests},   {"values", e::tests::valueTests},
    {"compiler", e::tests::compilerTests}, {"controls", e::tests::controlTests},
    {"examples", e::tests::exampleTests},  {"images", e::tests::imageTests},
    {"libraries", e::tests::libraryTests}, {"dependencies", e::tests::dependencyTests},
    {"legacy", e::tests::legacyTests},
};
} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout);
    QTextStream err(stderr);
    out.setCodec("UTF-8");
    err.setCodec("UTF-8");
    auto selected = app.arguments().mid(1);
    QStringList names;
    for (const auto &suite : suites)
        names << suite.name;
    if (selected == QStringList{"--list"}) {
        out << names.join('\n') << Qt::endl;
        return 0;
    }
    for (const auto &name : selected) {
        if (!names.contains(name)) {
            err << QStringLiteral("未知测试组 ") << name << Qt::endl;
            return 2;
        }
    }
    for (const auto &suite : suites) {
        if (!selected.isEmpty() && !selected.contains(suite.name))
            continue;
        try {
            suite.run();
            out << suite.name << QStringLiteral(" 通过") << Qt::endl;
        } catch (const std::exception &ex) {
            err << suite.name << "  " << QString::fromUtf8(ex.what()) << Qt::endl;
            return 1;
        }
    }
    return 0;
}
