#include "cli/driver.hpp"
#include "dependencies.hpp"
#include "lexer.hpp"
#include "preprocessor.hpp"
#include "support.hpp"
#include <QDirIterator>

namespace e::cli {
void Options::applyTo(Project &p) {
    require(!moduleTest || p.isModule(), "--module-test 仅用于易模块");
    if (!targetSet && !target.originalFormat && usesProjectTarget()) {
        target = MacroTarget::projectDefault(p);
        if (command == Command::Check && !keepGoing)
            target = target.artifactTarget(p);
        require(command != Command::Run || target.runnableHere(),
                "本机不能运行 " + target.name() + "，可改用 build 交叉编译。");
    }
    if (!definitions.isEmpty()) {
        const auto existing = p.index.value("宏定义");
        require(existing.isUndefined() || existing.isObject(), "工程宏定义应按名称和值分列");
        auto macros = existing.toObject();
        for (const auto &argument : definitions)
            defineMacro(macros, argument);
        p.index["宏定义"] = macros;
    }
    for (auto &file : supports)
        addSupport(p, file);
    // CMake module targets can live outside the source tree. Bind
    // their freshly built files for this invocation only.
    for (const auto &file : modules)
        Dependencies::addModule(p, file, true);
}

int Driver::verify(const Str &path, bool disk) {
    QStringList inputs;
    if (QFileInfo(path).isDir()) {
        QDirIterator it(path, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) {
            auto f = it.next();
            auto ext = QFileInfo(f).suffix().toLower();
            if (ext == "e" || ext == "ec")
                inputs << f;
        }
        inputs.sort();
    } else
        inputs << path;
    require(!inputs.isEmpty(), "没有找到 .e 或 .ec 文件");
    int ok = 0, e = 0, ec = 0;
    Stats total;
    for (auto &f : inputs) {
        try {
            auto raw = readFile(f);
            Stats n;
            auto libs = libraryPath(f);
            auto project = decodeLegacy(raw, libs, &n, {}, QFileInfo(f).absolutePath());
            Bytes b;
            if (disk) {
                QTemporaryDir temp;
                require(temp.isValid(), "无法创建临时工程目录");
                auto file = temp.filePath("工程.eproj");
                project.write(file);
                auto independent = Project::read(file);
                // Exercise the persisted interface without falling back to
                // either the original SDK or automatic project discovery.
                independent.root.clear();
                b = encodeLegacy(independent, {});
            } else {
                project.index = readProjectIndex(projectText(project.index));
                b = encodeLegacy(project, libs);
            }
            if (b != raw) {
                int pos = 0;
                while (pos < b.size() && pos < raw.size() && b[pos] == raw[pos])
                    ++pos;
                int diff = 0;
                for (int j = pos; j < qMin(b.size(), raw.size()); ++j)
                    if (b[j] != raw[j])
                        ++diff;
                err << f << Str("  首个差异 0x") << hex(pos) << "  " << raw.size() << Str(" → ") << b.size()
                    << Str("  差异 ") << diff;
                int shown = 0;
                for (int j = pos; j < qMin(b.size(), raw.size()) && shown < 10; ++j)
                    if (b[j] != raw[j]) {
                        ++shown;
                        err << "  " << hex(j) << " " << raw.mid(j, 1).toHex() << "/" << b.mid(j, 1).toHex();
                    }
                err << Qt::endl;
                continue;
            }
            if (originalFormat(project) == LegacyFormat::Module)
                ++ec;
            else
                ++e;
            ++ok;
            total.x86Statements += n.x86Statements;
            total.interfaceUnits += n.interfaceUnits;
            total.interfaceMethods += n.interfaceMethods;
            total.units += n.units;
            total.methods += n.methods;
            total.windows += n.windows;
            total.controls += n.controls;
            total.resources += n.resources;
            total.statements += n.statements;
            total.undecoded += n.undecoded;
            total.preserved += n.preserved;
            if (inputs.size() == 1)
                out << f << Str("  逐字节相同") << Qt::endl;
        } catch (const Error &x) {
            err << f << "  " << x.message << Qt::endl;
        }
    }
    out << Str("逐字节相同 ") << ok << "/" << inputs.size() << "  .e " << e << "  .ec " << ec << Qt::endl
        << total.summary() << Qt::endl;
    return ok == inputs.size() ? 0 : 1;
}
int Driver::tokens(const Project &p, bool json) {
    bool invalid = false;
    for (auto &file : p.editableSources()) {
        auto bytes = p.files.value(file);
        auto source = utf8(bytes);
        if (bytes.startsWith("\xef\xbb\xbf"))
            source.prepend(QChar(0xfeff));
        Lexer lexer(source);
        if (!json)
            out << file << "\n";
        for (;;) {
            auto t = lexer.next();
            auto kind = Token::kindName(t.kind);
            if (json) {
                Json obj{{"file", file},
                         {"kind", kind},
                         {"raw", t.raw},
                         {"spelling", t.spelling},
                         {"line", t.line},
                         {"column", t.column},
                         {"offset", t.offset},
                         {"length", t.length},
                         {"byteOffset", t.byteOffset},
                         {"byteLength", t.byteLength}};
                out << Str::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact)) << "\n";
            } else {
                auto literal = QJsonDocument(List{t.raw}).toJson(QJsonDocument::Compact);
                out << t.line << ":" << t.column << "\t" << kind << "\t"
                    << Str::fromUtf8(literal.mid(1, literal.size() - 2));
                if (t.raw != t.spelling)
                    out << Str(" → ") << t.spelling;
                out << "\n";
            }
            if (t.kind == TokenKind::End)
                break;
            if (t.kind == TokenKind::Invalid)
                invalid = true;
        }
    }
    return invalid ? 1 : 0;
}

int Driver::projectCommand(const Options &opt, Project &p, const Stats &stats) {
    const auto cmd = opt.command;
    const auto &path = opt.path, &dest = opt.dest;
    if (cmd == Command::Preprocess) {
        auto selected = preprocess(p, opt.target, true);
        for (auto &file : selected.editableSources()) {
            auto text = utf8(selected.files[file]);
            out << text;
            if (!text.endsWith('\n'))
                out << "\n";
        }
        return 0;
    }
    if (cmd == Command::CMake) {
        out << Str("已创建 ") << p.writeCMake(path) << Qt::endl;
        return 0;
    }
    if (cmd == Command::Inputs) {
        QStringList supports;
        auto inputs = Dependencies::buildInputs(p, path, opt.target, opt.scan, &supports);
        if (opt.json)
            out << Str::fromUtf8(dump({{"inputs", List::fromStringList(inputs)},
                                       {"supports", List::fromStringList(supports)},
                                       {"kind", isSupport(p)   ? "support"
                                                : p.isModule() ? "module"
                                                               : "program"}}));
        else
            out << inputs.join("\n") << Qt::endl;
        return 0;
    }
    if (cmd == Command::Targets) {
        auto deps = Dependencies::inspect(p);
        out << deps.summary() << Qt::endl;
        return !deps.nativeTargets().isEmpty() ? 0 : 1;
    }
    if (cmd == Command::Add) {
        require(path.endsWith(".eproj", Qt::CaseInsensitive), "请指定 .eproj 工程");
        if (dest.endsWith(".ec", Qt::CaseInsensitive) ||
            (dest.endsWith(".eproj", Qt::CaseInsensitive) && Project::read(dest).index["类型"] == "易模块"))
            Dependencies::addModule(p, dest);
        else if (dest.endsWith(".eproj", Qt::CaseInsensitive))
            addSupport(p, dest);
        else if (dest.endsWith(".npk", Qt::CaseInsensitive))
            fail("COM 包装库只用于原格式编辑和导出。可以用 ecc library 查看原接口。");
        else if (dest.endsWith(".fne", Qt::CaseInsensitive))
            Dependencies::addLibrary(p, dest);
        else
            Dependencies::addNativeLibrary(p, dest);
        p.write(path, true);
        out << Dependencies::inspect(p).summary() << Qt::endl;
        return 0;
    }
    if (cmd == Command::Tokens)
        return tokens(p, opt.json);
    if (cmd == Command::Inspect || cmd == Command::Source) {
        if (cmd == Command::Inspect) {
            out << p.index["名称"].toString() << "  " << p.index["类型"].toString() << Qt::endl;
            if (stats.units || stats.windows)
                out << stats.summary() << Qt::endl;
            for (auto entry : p.index["模块"].toArray()) {
                auto ref = entry.toObject();
                out << Str("引用易模块    ") << ref["名称"].toString() << "    "
                    << ref["路径"].toString(entry.toString()) << Qt::endl;
            }
            for (Str key : {"支持库", "源码", "窗口", "资源"}) {
                auto list = key == "资源"   ? p.localResources()
                            : key == "源码" ? p.editableSources()
                                            : p.paths(key);
                for (auto &name : list)
                    out << name << "  " << p.files[name].size() << '\n';
            }
        } else {
            for (auto &src : p.editableSources())
                out << utf8(p.files[src]);
        }
    } else if (cmd == Command::Import) {
        require(path.endsWith(".e", Qt::CaseInsensitive) || path.endsWith(".ec", Qt::CaseInsensitive),
                "只能导入 .e 或 .ec 文件");
        if (opt.module)
            p.index["类型"] = "易模块";
        Dependencies::rebase(p, QFileInfo(dest).absolutePath());
        p.write(dest);
        out << stats.summary() << Str("\n已生成 ") << dest << Qt::endl;
    } else {
        return compileCommand(opt, p);
    }
    return 0;
}
} // namespace e::cli
