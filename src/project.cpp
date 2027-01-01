#include "project.hpp"
#include "dependencies.hpp"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTextCodec>
#include <QThread>

namespace e {
BuildDirectory::~BuildDirectory() {
#ifdef Q_OS_WIN
    // Windows on ARM can keep the image mapped for over a second after
    // process exit. Retry promptly on release, even during parallel builds.
    if (isValid() && autoRemove()) {
        QElapsedTimer timer;
        timer.start();
        for (int delay = 10; timer.elapsed() < 3000; delay = qMin(160, delay * 2)) {
            if (QDir(path()).removeRecursively()) {
                setAutoRemove(false);
                return;
            }
            QThread::msleep(delay);
        }
    }
#endif
}
namespace {
const QStringList kinds{"源码", "窗口", "支持库", "资源"};
constexpr qint64 maxFile = 512 * 1024 * 1024;
const QMap<Id, Str> names{{0, ""},
                          {0x80000000, "通用型"},
                          {0x80000101, "字节型"},
                          {0x80000201, "短整数型"},
                          {0x80000301, "整数型"},
                          {0x80000401, "长整数型"},
                          {0x80000501, "小数型"},
                          {0x80000601, "双精度小数型"},
                          {0x80000002, "逻辑型"},
                          {0x80000003, "日期时间型"},
                          {0x80000004, "文本型"},
                          {0x80000005, "字节集"},
                          {0x80000006, "子程序指针"}};

Str member(const Str &root, const Str &file) {
    require(!file.isEmpty() && !QDir::isAbsolutePath(file) && !file.contains('\\') && !file.contains(':') &&
                !file.contains(QChar::Null) && QDir::cleanPath(file) == file && !file.startsWith("../") &&
                file != ".." && file != ".",
            "工程路径无效 " + file);
    Str name = root;
    for (auto &part : file.split('/')) {
        name += "/" + part;
        require(!QFileInfo(name).isSymLink(), "工程路径包含符号链接 " + file);
    }
    return name;
}
} // namespace

Bytes readFile(const Str &path) {
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        fail("无法读取 " + path + " " + f.errorString());
    require(f.size() <= maxFile, "文件过大 " + path);
    auto data = f.readAll();
    require(f.error() == QFileDevice::NoError, "读取失败 " + path);
    return data;
}
void saveFile(const Str &path, const Bytes &bytes) {
    for (unsigned delay = 10;; delay *= 2) {
        QSaveFile f(path);
        if (!f.open(QIODevice::WriteOnly))
            fail("写入失败 " + path + " 无法创建临时文件 " + f.errorString());
        if (f.write(bytes) != bytes.size())
            fail("写入失败 " + path + " " + f.errorString());
        if (f.commit())
            return;
#ifdef Q_OS_WIN
        // A background module scan can briefly hold the old file without
        // delete sharing. Keep the atomic replacement even on retries.
        if (f.error() == QFileDevice::RenameError && delay <= 160) {
            QThread::msleep(delay);
            continue;
        }
#endif
        fail("写入失败 " + path + " 无法提交文件 " + f.errorString());
    }
}
Str utf8(const Bytes &bytes) {
    auto b = bytes.startsWith("\xef\xbb\xbf") ? bytes.mid(3) : bytes;
    Str s = Str::fromUtf8(b);
    require(!s.contains(QChar::Null) && s.toUtf8() == b, "需要有效的 UTF-8 文本");
    return s;
}
Json json(const Bytes &bytes) {
    QJsonParseError error;
    auto doc = QJsonDocument::fromJson(utf8(bytes).toUtf8(), &error);
    require(doc.isObject(), Str("JSON 解析失败，位置 %1  %2").arg(error.offset).arg(error.errorString()));
    return doc.object();
}
Bytes dump(const Json &j) {
    return QJsonDocument(j).toJson(QJsonDocument::Indented);
}
Str safeName(const Str &s) {
    Str name = s.trimmed().normalized(Str::NormalizationForm_C).left(80);
    name.replace(QRegularExpression(R"([\\/:*?"<>|\x00-\x1f])"), "_");
    while (name.endsWith('.') || name.endsWith(' '))
        name.chop(1);
    if (name.isEmpty() || name.contains(QRegularExpression("^(CON|AUX|PRN|NUL|LPT[1-9]|COM[1-9])(\\.|$)",
                                                           QRegularExpression::CaseInsensitiveOption)))
        name.prepend('_');
    return name;
}
Str hex(Id v) {
    return Str("%1").arg(v, 8, 16, QChar('0'));
}
Str quote(Str s) {
    if (s.contains("“") || s.contains("”") || s.contains('\n') || s.contains('\r') ||
        s.contains(QChar::Null)) {
        auto b = QJsonDocument(List{s}).toJson(QJsonDocument::Compact);
        return Str::fromUtf8(b.mid(1, b.size() - 2));
    }
    return "“" + s + "”";
}
Str unquote(const Str &s) {
    if (s.startsWith("“") && s.endsWith("”"))
        return s.mid(1, s.size() - 2);
    auto a = QJsonDocument::fromJson("[" + s.toUtf8() + "]").array();
    require(a.size() == 1 && a.at(0).isString(), "无效文本常量 " + s);
    return a.at(0).toString();
}

Str basicType(Id type) {
    return names.value(type);
}
Id basicId(const Str &name) {
    return names.key(name == "字节集型" ? "字节集" : name, ~Id(0));
}
void Project::add(const Str &kind, const Str &file, const Bytes &data) {
    require(kinds.contains(kind) && !files.contains(file), "工程项重复或无效 " + file);
    files[file] = data;
    auto paths = index[kind].toArray();
    paths.append(file);
    index[kind] = paths;
}
Str Project::uniquePath(const Str &dir, const Str &stem, const Str &ext) const {
    auto prefix = dir + "/" + safeName(stem);
    Str file = prefix + ext;
    for (int n = 2; QStringList(files.keys()).contains(file, Qt::CaseInsensitive); ++n)
        file = prefix + "_" + Str::number(n) + ext;
    return file;
}
QStringList Project::paths(const Str &kind) const {
    QStringList result;
    for (auto p : index[kind].toArray())
        result << p.toString();
    return result;
}
QStringList Project::editableSources() const {
    auto list = paths("源码");
    for (auto v : index["模块"].toArray())
        for (auto f : v.toObject()["接口源码"].toArray())
            list.removeAll(f.toString());
    return list;
}
QStringList Project::localResources() const {
    auto list = paths("资源");
    for (auto ref : index.value("模块").toArray())
        for (auto name : ref.toObject()["接口"].toObject()["资源"].toArray())
            list.removeAll(name.toString());
    return list;
}
void Project::validate() const {
    require(index["格式"] == "易工程" && index["版本"] == projectVersion, "不支持的工程格式或版本");
    require(!index.contains("源码支持库") || index["源码支持库"].isArray(), "源码支持库应为工程路径数组");
    require(!index.contains("模块") || index["模块"].isArray(), "易模块引用应为数组");
    QSet<Str> seen;
    for (auto &k : kinds) {
        require(!index.contains(k) || index[k].isArray(), "无效工程项 " + k);
        for (auto &path : paths(k)) {
            auto key = path.normalized(Str::NormalizationForm_C).toCaseFolded();
            require(!seen.contains(key), "重复工程路径 " + path);
            seen.insert(key);
            require(files.contains(path), "缺少工程文件 " + path);
            if (k == "源码") {
                require(path.endsWith(".ecc", Qt::CaseInsensitive), "源码必须使用 .ecc " + path);
                utf8(files[path]);
            } else if (k != "资源") {
                json(files[path]);
            }
        }
    }
    require(files.size() == seen.size(), "存在未登记的工程文件");
}
Project Project::read(const Str &path) {
    Project p;
    p.index = readProjectIndex(readFile(path));
    auto root = QFileInfo(path).absolutePath();
    p.root = root;
    p.entryPath = QFileInfo(path).absoluteFilePath();
    qint64 size = 0;
    for (auto &k : kinds) {
        for (auto &entry : p.paths(k)) {
            auto data = readFile(member(root, entry));
            size += data.size();
            require(size <= maxFile, "工程过大");
            p.files[entry] = data;
        }
    }
    p.validate();
    migrateModuleInterfaces(p);
    return p;
}
void Project::write(const Str &path, bool overwrite) const {
    validate();
    auto info = QFileInfo(path);
    auto root = info.absolutePath();
    require(info.suffix().compare("eproj", Qt::CaseInsensitive) == 0, "需要 .eproj 工程路径");
    require(overwrite || !info.exists(), "工程已存在 " + path);
    const auto content = projectText(index);
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        auto target = member(root, it.key());
        require(target.compare(info.absoluteFilePath(), Qt::CaseInsensitive) != 0, "工程文件与成员冲突");
        require(overwrite || !QFileInfo::exists(target), "文件已存在 " + target);
    }
    require(QDir().mkpath(root), "无法创建目录 " + root);
    for (auto it = files.cbegin(); it != files.cend(); ++it) {
        auto target = member(root, it.key());
        require(QDir().mkpath(QFileInfo(target).absolutePath()), "无法创建目录 " + target);
        if (overwrite && QFileInfo::exists(target) && readFile(target) == it.value())
            continue;
        saveFile(target, it.value());
    }
    if (!overwrite || !info.exists() || readFile(path) != content)
        saveFile(path, content);
}
Str Project::writeCMake(const Str &path) const {
    QFileInfo entry(path);
    require(entry.suffix().compare("eproj", Qt::CaseInsensitive) == 0 && entry.isFile(),
            "请先保存为 .eproj 工程");
    auto file = entry.fileName();
    require(!file.contains(QRegularExpression(R"([;<>#\r\n\\])")), "CMake 不支持此工程文件名 " + file);
    // Bracket arguments keep $, quotes, parentheses and spaces literal.
    auto literal = [](const Str &value) {
        Str equal = "=";
        while (value.contains("]" + equal + "]"))
            equal += "=";
        return "[" + equal + "[" + value + "]" + equal + "]";
    };
    bool module = index["类型"] == "易模块";
    bool support = index["类型"] == "支持库";
    auto target = Str(module ? "module" : support ? "support" : "app");
    auto command = Str(module    ? "easy_add_module"
                       : support ? "easy_add_support_library"
                                 : "easy_add_executable");
    auto text = Str("cmake_minimum_required(VERSION 3.20)\n"
                    "project(EasyProject LANGUAGES CXX)\n"
                    "find_package(EasyLanguage CONFIG REQUIRED)\n\n") +
                command + "(" + target + " PROJECT " + literal(file) + " OUTPUT_NAME " +
                literal(entry.completeBaseName()) + ")\n";
    auto dest = entry.dir().absoluteFilePath("CMakeLists.txt");
    QFile output(dest);
    require(output.open(QIODevice::WriteOnly | QIODevice::NewOnly),
            QFileInfo::exists(dest) ? "已存在 CMakeLists.txt，保留原文件。"
                                    : "无法新建 " + dest + " " + output.errorString());
    auto bytes = text.toUtf8();
    if (output.write(bytes) != bytes.size() || !output.flush()) {
        output.remove();
        fail("写入失败 " + dest);
    }
    return dest;
}
Project Project::create(const Str &name, bool window) {
    Project p;
    p.index["名称"] = name;
    Str text = ".版本 2\n";
    if (window) {
        text += ".程序集 窗口程序集1\n";
        p.add("窗口", "窗口/_启动窗口.efrm",
              dump({{"名称", "_启动窗口"},
                    {"程序集", "窗口程序集1"},
                    {"标题", name},
                    {"左边", 50},
                    {"顶边", 50},
                    {"宽度", 380},
                    {"高度", 250},
                    {"组件", List{}}}));
    } else {
        text += ".程序集 程序集1\n.子程序 _启动子程序, 整数型\n返回 (0)\n";
    }
    p.add("源码", window ? "源码/窗口程序集1.ecc" : "源码/程序集1.ecc", text.toUtf8());
    p.add("支持库", "支持库/krnln.elib",
          dump({{"名称", "krnln"},
                {"说明", "系统核心支持库"},
                {"标识", "d09f2340818511d396f6aaf844c7e325"},
                {"版本", "5.7"}}));
    return p;
}
Project Project::createModule(const Str &name) {
    auto p = create(name, false);
    p.index["类型"] = "易模块";
    p.files[p.paths("源码").first()] = R"ecc(.版本 2
.程序集 程序集1

.子程序 _启动子程序, 整数型, , 模块初始化
_临时子程序 ()
返回 (0)

.子程序 _临时子程序, , , 在这里编写模块测试。发布和被引用时会清空本子程序。

.子程序 命令1, 整数型, 公开
返回 (0)
)ecc";
    return p;
}
Project Project::createSupport(const Str &name) {
    auto p = create(name, false);
    p.index["类型"] = "支持库";
    p.index["库版本"] = "1.0";
    p.files[p.paths("源码").first()] = ".版本 2\n.程序集 程序集1\n.子程序 命令1, 整数型, 公开\n返回 (0)\n";
    return p;
}
Str Stats::summary() const {
    auto result =
        Str("%1 个程序集，%2 个子程序，%3 个窗口，%4 个组件，%5 项资源，%6 行，%7 行未解码，%8 个子程序含兼容数据")
            .arg(units - interfaceUnits)
            .arg(methods - interfaceMethods)
            .arg(windows)
            .arg(controls)
            .arg(resources)
            .arg(statements)
            .arg(undecoded)
            .arg(preserved);
    if (x86Statements)
        result += Str("，%1 条原版 x86 语句已加条件保护").arg(x86Statements);
    if (interfaceUnits)
        result +=
            Str("，另有 %1 个模块接口单元、%2 个模块子程序声明").arg(interfaceUnits).arg(interfaceMethods);
    return result;
}
Str libraryPath(const Str &input) {
    auto custom = qEnvironmentVariable("ECC_LIB");
    if (!custom.isEmpty())
        return QDir(custom).absolutePath();
    for (auto root :
         {QFileInfo(input).absolutePath(), QDir::currentPath(), QCoreApplication::applicationDirPath()}) {
        QDir d(root);
        do {
            for (auto sub : {"lib", "installed/e/lib"})
                if (QFileInfo::exists(d.filePath(Str(sub) + "/krnln.fne")))
                    return d.absoluteFilePath(sub);
        } while (d.cdUp());
    }
#ifdef Q_OS_WIN
    // An Explorer-launched installation has no checkout in its parent
    // directories. Read the original SDK in place if it is installed.
    for (auto key : {"ProgramFiles(x86)", "ProgramFiles"}) {
        auto root = qEnvironmentVariable(key);
        if (root.isEmpty())
            continue;
        QDir lib(QDir(root).filePath("e/lib"));
        if (lib.exists("krnln.fne"))
            return lib.absolutePath();
    }
#endif
    return {};
}
Project open(const Str &path, Stats *stats) {
    auto ext = QFileInfo(path).suffix().toLower();
    if (ext == "eproj")
        return Project::read(path);
    if (ext == "ecc") {
        Project p;
        p.index["名称"] = QFileInfo(path).completeBaseName();
        p.root = QFileInfo(path).absolutePath();
        p.entryPath = QFileInfo(path).absoluteFilePath();
        p.add("源码", QFileInfo(path).fileName(), readFile(path));
        p.validate();
        return p;
    }
    require(ext == "e" || ext == "ec", "需要 .e、.ec、.eproj 或 .ecc");
    auto project =
        decodeLegacy(readFile(path), libraryPath(path), stats, {}, QFileInfo(path).absolutePath());
    project.index["名称"] = QFileInfo(path).completeBaseName();
    project.entryPath = QFileInfo(path).absoluteFilePath();
    return project;
}
} // namespace e
