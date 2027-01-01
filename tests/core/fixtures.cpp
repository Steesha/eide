#include "fixtures.hpp"
#include <QProcess>

namespace e::tests {
void test(bool ok, const Str &s) {
    require(ok, "测试失败  " + s);
}

Project windowWithControls(const Str &name) {
    auto p = Project::create(name);
    auto file = p.paths("窗口").first();
    auto form = json(p.files[file]);
    form["组件"] = List{Json{{"类型", "按钮"},
                             {"名称", "按钮1"},
                             {"标题", "按钮"},
                             {"左边", 119},
                             {"顶边", 120},
                             {"宽度", 136},
                             {"高度", 48}},
                        Json{{"类型", "标签"},
                             {"名称", "标签1"},
                             {"标题", ""},
                             {"左边", 51},
                             {"顶边", 24},
                             {"宽度", 272},
                             {"高度", 40}}};
    p.files[file] = dump(form);
    p.files[p.paths("源码").first()] += ".子程序 _按钮1_被单击\n标签1.标题 ＝ “测试”\n";
    return p;
}
Project console(const Str &body) {
    auto p = Project::create("例程", false);
    p.files[p.paths("源码").first()] =
        (".版本 2\n.程序集 主程序\n.子程序 _启动子程序, 整数型\n" + body + "\n").toUtf8();
    return p;
}
Str run(const Project &p, QStringList arguments, int code, Bytes input, bool debug) {
    BuildDirectory temp;
    test(temp.isValid(), "创建临时目录");
    auto file = temp.filePath("本机程序");
#ifdef Q_OS_WIN
    file += ".exe";
#endif
    build(p, file, debug);
    QProcess process;
    auto env = QProcessEnvironment::systemEnvironment();
    env.remove("ECC_DEBUG_PIPE");
    env.insert("QT_QPA_PLATFORM", "offscreen");
    process.setProcessEnvironment(env);
    process.start(file, arguments);
    test(process.waitForStarted(), "启动失败 " + process.errorString());
    if (!input.isEmpty())
        process.write(input);
    process.closeWriteChannel();
    if (!process.waitForFinished(15000)) {
        process.kill();
        process.waitForFinished();
        fail("程序执行超时");
    }
    auto err = Str::fromUtf8(process.readAllStandardError());
    test(process.exitStatus() == QProcess::NormalExit && process.exitCode() == code,
         Str("退出码 %1 ").arg(process.exitCode()) + err);
    return (code ? err : Str::fromUtf8(process.readAllStandardOutput())).replace("\r\n", "\n");
}
} // namespace e::tests
