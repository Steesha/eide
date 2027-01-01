#pragma once
#include "target.hpp"

namespace e::cli {
enum class Command {
    Help,
    New,
    Import,
    Compact,
    Export,
    Inspect,
    Targets,
    Macros,
    Preprocess,
    Inputs,
    CMake,
    Toolchain,
    Add,
    Source,
    Tokens,
    Verify,
    Ports,
    Library,
    Check,
    IR,
    Object,
    Build,
    Run,
    Unknown
};

struct Options {
    Command command = Command::Help;
    Str path, dest;
    MacroTarget target = MacroTarget::host();
    QStringList definitions, modules, arguments, supports;
    bool support = false, console = false, module = false;
    bool json = false, types = false, scan = false, disk = false;
    bool debug = false, replaceOutput = false, targetSet = false, keepGoing = false, moduleTest = false;

    bool emitsFile() const;
    bool usesProjectTarget() const;
    bool acceptsDefinitions() const;
    bool acceptsModules() const;
    bool exportsModule() const;
    void applyTo(Project &project);
};

Command commandNamed(const Str &name);
Options parseOptions(const QStringList &arguments);
} // namespace e::cli
