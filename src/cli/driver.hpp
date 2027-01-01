#pragma once
#include "cli/options.hpp"
#include "project.hpp"
#include <QTextStream>

namespace e::cli {
class Driver {
public:
    using Serve = int (*)(const QStringList &);
    Driver(QTextStream &output, QTextStream &errors, Serve serve = nullptr)
        : out(output), err(errors), serve(serve) {}
    int run(const QStringList &args);

private:
    QTextStream &out;
    QTextStream &err;
    Serve serve;
    bool framedMessages = false;
    void buildMessage(QTextStream &stream, const Str &message);
    void usage(Command topic = Command::Help);
    int execute(Options opt);
    int verify(const Str &path, bool disk);
    int portInventory(const Str &path, bool machine);
    int library(const Options &opt);
    int tokens(const Project &project, bool json);
    int projectCommand(const Options &opt, Project &project, const Stats &stats);
    int compileCommand(const Options &opt, const Project &project);
};
} // namespace e::cli
