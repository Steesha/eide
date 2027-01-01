#include "project.hpp"
#include "libs/catalog.hpp"
#include <QRegularExpression>

namespace e {
// These Delphi libraries construct their SDK type and command tables at
// startup. The 1.0 interface follows GetNewInf's exact slot order, including
// empty entries. Never execute a plug-in to populate the editor.
Library dynamicVcl(const Bytes &image) {
    if (image.contains("{6793B367-79D9-43F3-88B7-5EB6CF04B618}"))
        return catalog::vclbaseLibrary();
    if (image.contains("{03085BE0-BB7A-4CAF-A49A-5A0D6BA8B3E2}"))
        return catalog::jediLibrary();
    return {};
}

// An NPK contains translations and COM dispatch IDs. Its member names are
// retained for editing and legacy export only. No native target activates
// these objects or attempts to dispatch calls through the wrapper.
Library readNpk(const Str &path, const Bytes &data) {
    auto text = gb(data);
    require(text.startsWith("@@ 易语言COM包装支持库"), "无效的易语言 COM 包装库");
    Library lib;
    lib.name = QFileInfo(path).fileName();
    lib.major = 1;
    QMap<Str, Str> names;
    bool entries = false;
    static const QRegularExpression record("^\\d+,\\s*\\{[^}]+\\},\\s*([^,]+),");
    int last = -1;
    for (auto &raw : text.split('\n')) {
        auto line = raw.trimmed();
        if (line.isEmpty())
            continue;
        if (line.startsWith("@@ ")) {
            auto kind = line.section('=', 0, 0).mid(3).trimmed();
            auto parts = line.section('=', 1).trimmed().split(',');
            for (auto &part : parts)
                part = part.trimmed();
            if (kind == "TypeLib" || kind == "类型库") {
                lib.guid = parts.value(0) + "#" + parts.value(1) + "#" + parts.value(2);
                lib.caption = parts.value(3);
            } else if (kind == "OCX" || kind == "组件") {
                lib.guid = parts.value(0) + "##0";
                lib.caption = parts.value(1);
            }
            entries = kind == "接口" || kind == "Interface";
            last = -1;
        } else if (entries) {
            auto m = record.match(line);
            if (!m.hasMatch())
                continue;
            auto name = m.captured(1).trimmed();
            if (!names.contains(name))
                lib.completions.append({name, {}, {}});
            lib.interfaceData += line.remove(' ');
        } else if (line.startsWith("##1 ") || line.startsWith("##0 ")) {
            auto original = line.section('=', 0, 0).mid(4).trimmed();
            auto translated = line.section('=', 1).trimmed();
            last = -1;
            auto pieces = original.split('.');
            if (line.startsWith("##0 ")) {
                names[original] = Str{};
                continue;
            }
            if (pieces.size() > 2)
                continue;
            auto name = translated.isEmpty() ? pieces.last() : translated;
            names[original] = name;
            auto owner = pieces.size() == 1 ? Str{} : names.value(pieces[0], pieces[0]);
            if (pieces.size() > 1 && owner.isEmpty())
                continue;
            last = lib.completions.size();
            lib.completions.append({name, owner, {}});
        } else if (last >= 0) {
            auto &help = lib.completions[last].help;
            if (help.size() < 2048)
                help += (help.isEmpty() ? Str{} : "\n") + line;
        }
    }
    require(!lib.guid.isEmpty() && !lib.interfaceData.isEmpty(), "COM 包装库缺少组件标识或接口信息");
    return lib;
}
} // namespace e
