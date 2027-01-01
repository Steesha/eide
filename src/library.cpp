#include "wire.hpp"
#include "font.hpp"
#include <QRegularExpression>
#include <QDateTime>
#include <QMutex>
#include <array>
#include <optional>
#include <cmath>
#include <cstring>

namespace e {
namespace {
// Core types are 1-based, as defined by the SDK in krnllib.h. Some FNE files
// construct the property tables only at GetNewInf time. Their on-disk tables
// can therefore be empty. Names below were checked against the installed SDK.
const Str coreNames =
    "窗口 报表 菜单 字体 编辑框 图片框 外形框 画板 分组框 标签 按钮 选择框 单选框 组合框 列表框 选择列表框 横向滚动条 纵向滚动条 进度条 滑块条 选择夹 影像框 日期框 月历 驱动器框 目录框 文件框 颜色选择器 超级链接框 调节器 通用对话框 时钟 打印机 字段信息 数据报 数据报 客户 服务器 端口 打印设置信息 表格 数据源 通用提供者 数据库提供者 图形按钮 外部数据库 外部数据提供者 对象 变体型 变体类型 无法载入的窗口组件";
const QMap<int, Str> coreProps{
    {1,
     "*标题 边框 底色 底图 底图方式 背景音乐 播放次数 控制按钮 最大化按钮 最小化按钮 位置 可否移动 图标 回车下移焦点 Esc键关闭 F1键打开帮助 帮助文件名 帮助标志值 在任务条中显示 随意移动 外形 总在最前 保持标题条激活 窗口类名"},
    {3, "标题 选中 禁止 可视"},
    {5,
     "*内容 边框 文本颜色 背景颜色 字体 隐藏选择 最大允许长度 是否允许多行 滚动条 对齐方式 输入方式 密码遮盖字符 转换方式 调节器方式 调节器底限值 调节器上限值 起始选择位置 被选择字符数 被选择文本 数据源 数据列"},
    {6, "*边框 背景颜色 图片 显示方式 播放动画 数据源 数据列"},
    {7, "*背景颜色 外形 线条效果 线型 线宽 线条颜色 填充颜色"},
    {8,
     "*边框 画板背景色 底图 底图方式 自动重画 绘画单位 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本颜色 文本背景颜色 字体 画板宽度 画板高度"},
    {9, "*标题 对齐方式 文本颜色 背景颜色 字体"},
    {10,
     "*标题 效果 边框 渐变边框宽度 渐变边框颜色1 渐变边框颜色2 渐变边框颜色3 字体 文本颜色 背景颜色 底图 底图方式 渐变背景方式 渐变背景颜色1 渐变背景颜色2 渐变背景颜色3 横向对齐方式 是否自动折行 纵向对齐方式 数据源 数据列"},
    {11, "*图片 类型 标题 横向对齐方式 纵向对齐方式 字体"},
    {12,
     "*图片 按钮形式 平面 标题 标题居左 横向对齐方式 纵向对齐方式 文本颜色 背景颜色 字体 选中 数据源 数据列"},
    {13, "*图片 按钮形式 平面 标题 标题居左 横向对齐方式 纵向对齐方式 文本颜色 背景颜色 字体 选中"},
    {14,
     "*类型 内容 最大文本长度 起始选择位置 被选择字符数 被选择文本 自动排序 行间距 文本颜色 背景颜色 字体 现行选中项 列表项目 项目数值 数据源 数据列 除去重复"},
    {15,
     "*边框 自动排序 多列 行间距 文本颜色 背景颜色 字体 允许选择多项 现行选中项 列表项目 项目数值 数据源 数据列 除去重复"},
    {16, "*边框 自动排序 多列 行间距 单选 字体 现行选中项 列表项目 项目数值"},
    {17, "*最小位置 最大位置 页改变值 行改变值 位置 允许拖动跟踪"},
    {18, "*最小位置 最大位置 页改变值 行改变值 位置 允许拖动跟踪"},
    {19, "*边框 方向 显示方式 最小位置 最大位置 位置"},
    {20,
     "*边框 方向 刻度类型 单位刻度值 允许选择 首选择位置 选择长度 页改变值 行改变值 最小位置 最大位置 位置"},
    {21, "*表头方向 允许多行表头 字体 子夹管理 现行子夹 隐藏自身 是否填充背景 背景颜色"},
    {22, "*文件名 居中播放 透明背景 播放 播放次数"},
    {23, "*允许编辑 附件类型 今天 最小日期 最大日期 字体 边框 数据源 数据列"},
    {24,
     "*不显示今天 不圈注今天 开始星期首日 显示星期序号 滚动月数 今天 最小日期 最大日期 允许选择多天 最多选择天数 首选择日 尾选择日 字体 文本颜色 背景颜色 内背景颜色 标题颜色 标题背景颜色 非本月颜色 边框"},
    {25, "*驱动器 类型 文本颜色 背景颜色 字体"},
    {26, "*目录 边框 背景颜色 字体"},
    {27,
     "*目录 被选择文件 允许选择多项 通配符 通常 存档 只读 系统 隐藏 最小日期 最大日期 边框 文本颜色 背景颜色 字体"},
    {28, "*颜色 允许透明"},
    {29, "*标题 类型 电子信箱地址 Internet地址 文本颜色 访问后的颜色 热点颜色 背景颜色 边框 字体"},
    {30, "*方向 热点跟踪"},
    {31,
     "*类型 标题 文件名 过滤器 初始过滤器 初始目录 默认文件后缀 创建时提示 文件必须存在 文件覆盖提示 目录必须存在 不改变目录 字体颜色 加粗 倾斜 删除线 下划线 字体名称 字体大小 帮助文件名 帮助命令 帮助标志值"},
    {32, "*时钟周期"},
    {33,
     "*绘画单位 画笔类型 画出方式 画笔粗细 画笔颜色 刷子类型 刷子颜色 文本颜色 文本背景颜色 字体 打印作业名 打印份数 多份打印方式 最小页号 最大页号 首页页号 末页页号 打印选择区 左边空 顶边空 右边空 底边空 当前页号 已打印份数 打印区宽度 打印区高度 打印被中止"},
    {35, "*端口"},
    {36, "*端口"},
    {37, "*"},
    {38, "*端口"},
    {39,
     "*端口号 波特率 数据位数 停止位数 奇偶校验 事件字符 等待时间 自动启动 奇偶校验方案 流控制方案 Rts流控制 Dtr流控制"},
    {41,
     "*数据源 表格线颜色 背景颜色 缩放比 允许选择块 显示标尺 显示空表格线 禁止调整行高 禁止调整列宽 允许粘贴扩展"},
    {42, "*数据提供者 只读 允许添加 允许删除"},
    {43, "*初始行数 初始列数"},
    {44, "*数据库文件名 字节集字段处理 数据库密码"},
    {45, "*类型 选中 正常图片 点燃图片 按下图片 禁止图片 透明颜色"},
    {47, "*连接文本 查询SQL"},
};
void coreFallback(Library &lib) {
    lib.types = coreNames.split(' ');
    static const QMap<int, Str> events{
        {1,
         "创建完毕 可否被关闭 将被销毁 位置被改变 尺寸被改变 被激活 被取消激活 空闲 首次激活 托盘事件 被显示 被隐藏 窗口可否被关闭"},
        {3, "被选择"},
        {5, "内容被改变 调节钮被按下"},
        {8, "绘画"},
        {10, "反馈事件"},
        {11, "被单击"},
        {12, "被单击"},
        {13, "被单击"},
        {14, "列表项被选择 编辑内容被改变 将弹出列表 列表被关闭 双击选择"},
        {15, "列表项被选择 双击选择"},
        {16, "列表项被选择 选中状态被改变 双击选择"},
        {17, "位置被改变"},
        {18, "位置被改变"},
        {20, "位置被改变"},
        {21, "被单击 将改变子夹 子夹被改变"},
        {23, "选择日期被改变"},
        {24, "选择日期被改变"},
        {25, "驱动器被改变"},
        {26, "目录被改变"},
        {27, "选择文件被改变 双击选择"},
        {28, "颜色被改变"},
        {30, "调节钮被按下"},
        {32, "周期事件"},
        {35, "数据到达"},
        {36, "数据到达"},
        {37, "数据到达 连接断开"},
        {38, "数据到达 客户进入 客户离开"},
        {39, "收到信号 数据到达"},
        {41, "光标位置改变 选择行列数改变 内容被改变 行高被改变 列宽被改变 尺寸被扩展"},
        {42, "当前记录改变 添加记录 删除记录"},
        {45, "被单击"}};
    for (auto it = events.cbegin(); it != events.cend(); ++it)
        lib.events[it.key()] = it.value().split(' ');
    if (!lib.eventSignatures.value(5).contains("调节钮被按下"))
        lib.eventSignatures[5]["调节钮被按下"] = {"", {"按钮值, 整数型"}};
    // Runtime-initialized member indices returned by the core 5.7 SDK.
    static const QMap<int, QVector<int>> members{
        {1, {215, 216, 217, 218, 219, 220, 221, 222, 223, 224, 225, 226,
             227, 228, 229, 333, 334, 428, 430, 432, 450, 451, 626}},
        {5, {332}},
        {8, {280, 281, 282, 283, 284, 285, 286, 287, 288, 289, 290, 291, 292, 293,
             294, 295, 296, 297, 298, 299, 300, 301, 302, 303, 304, 305, 454, 624}},
        {10, {623}},
        {14, {234, 235, 236, 237, 238, 239, 240, 241, 242, 243, 244, 245}},
        {15, {246, 247, 248, 249, 250, 251, 252, 253, 254, 255, 256, 257, 258, 259, 260, 261, 262, 263}},
        {16, {264, 265, 266, 267, 268, 269, 270, 271, 272, 273, 274, 275, 276, 277, 278, 279}},
        {21, {230, 231, 232}},
        {29, {429}},
        {31, {233}},
        {33, {306, 307, 308, 309, 310, 311, 312, 313, 314, 315, 316, 317, 318, 319, 320, 321,
              322, 323, 324, 325, 326, 327, 328, 329, 330, 331, 634, 635, 636, 637, 649, 657}},
        {35, {436, 437}},
        {36, {436, 437}},
        {37, {438, 439, 440, 449}},
        {38, {441, 447, 448, 452}},
        {39, {442, 443, 444, 571}},
        {41, {525, 526, 527, 528, 529, 530, 531, 532, 533, 534, 535, 536, 537, 538}},
        {42, {456, 457, 458, 459, 460, 461, 462, 463, 464, 465, 466, 467, 468, 469, 470, 471, 472, 473,
              474, 475, 476, 477, 478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491,
              492, 493, 494, 495, 496, 497, 498, 499, 500, 501, 502, 503, 504, 505, 506, 507, 508, 509,
              510, 511, 512, 513, 514, 515, 516, 517, 518, 519, 520, 521, 522, 523, 524, 575, 576}},
        {46,
         {539, 540, 541, 542, 543, 544, 545, 546, 547, 548, 549, 550, 551, 552, 553, 554, 555, 573, 574}},
        {49, {608, 609, 610, 611, 612, 613, 614, 615, 616, 617, 618, 619, 627, 628}}};
    lib.members = members;
    for (auto it = coreProps.begin(); it != coreProps.end(); ++it) {
        Str s = it.value();
        if (s.startsWith('*'))
            s.replace(0, 1, "左边 顶边 宽度 高度 标记 可视 禁止 鼠标指针 ");
        lib.props[it.key()] = s.split(' ', Qt::SkipEmptyParts);
    }
    lib.props[4] = fontFields;
    lib.propTypes[4] = fontTypes;
    for (int index : {17, 18, 19, 20}) {
        auto &types = lib.propTypes[index];
        if (types.size() == lib.props.value(index).size())
            continue;
        types.clear();
        for (auto &property : lib.props.value(index)) {
            if (property == "标记")
                types << "文本型";
            else if (property == "鼠标指针")
                types << "字节集";
            else if (property == "可视" || property == "禁止" || property == "允许拖动跟踪" ||
                     property == "允许选择")
                types << "逻辑型";
            else
                types << "整数型";
        }
    }
    lib.props[34] = Str("名称 类型 最大文本长度").split(' ');
    lib.propTypes[34] = Str("文本型 整数型 整数型").split(' ');
    lib.props[40] =
        Str("纸张类型 纸张方向 左边距 上边距 右边距 下边距 页号位置 打印份数 首页打印页号 是否打印到文件 打印文件名 自动填充 自动添加表格线 奇偶页方式 打印范围方式 起始打印位置 结束打印位置 每页打印行数 打印缩放比")
            .split(' ');
    lib.propTypes[40] =
        Str("整数型 整数型 整数型 整数型 整数型 整数型 整数型 整数型 整数型 逻辑型 文本型 逻辑型 逻辑型 整数型 整数型 整数型 整数型 整数型 整数型")
            .split(' ');
    for (int index : {5, 10, 14}) {
        auto &types = lib.propTypes[index];
        auto names = lib.props.value(index);
        while (types.size() < names.size())
            types << Str{};
        for (int i = 0; i < names.size(); ++i) {
            auto name = names[i];
            if (QStringList{"标记", "标题", "内容", "被选择文本", "密码遮盖字符"}.contains(name))
                types[i] = "文本型";
            else if (QStringList{"可视", "禁止", "隐藏选择", "是否允许多行", "是否自动折行", "自动排序",
                                 "除去重复"}
                         .contains(name))
                types[i] = "逻辑型";
            else if (QStringList{"列表项目", "项目数值", "底图"}.contains(name) ||
                     (index != 14 && name == "鼠标指针"))
                types[i] = "字节集";
            else if (types[i].isEmpty() && !name.startsWith("数据"))
                types[i] = "整数型";
        }
    }
    for (auto it = lib.props.cbegin(); it != lib.props.cend(); ++it) {
        int index = it->indexOf("字体");
        if (index < 0)
            continue;
        auto &types = lib.propTypes[it.key()];
        while (types.size() <= index)
            types << Str{};
        types[index] = "字体";
    }
    coreSymbols(lib);
}
Str key(Str guid) {
    return guid.remove(QRegularExpression("[-{}]")).toLower();
}

// Read only published LIB_INFO fields. No loads, relocations or execution.
class Image {
    struct Section {
        Id va, size, file;
        bool executable;
        Id memory;
    };
    Bytes b;
    QVector<Section> sections;

public:
    explicit Image(const Bytes &data) : b(data) {
        require(b.startsWith("MZ"), "需要 PE32 格式的支持库");
        auto p = u(60);
        require(p + quint64(248) <= quint64(b.size()) && u(p) == 0x4550 && (u(p + 24) & 65535) == 0x10b,
                "支持库 PE 头无效");
        int count = int(u(p + 4) >> 16);
        require(count <= 128, "支持库节表无效");
        Id base = u(p + 52), off = p + 24 + (u(p + 20) & 65535);
        for (int i = 0; i < count; ++i, off += 40)
            sections.append(
                {base + u(off + 12), u(off + 16), u(off + 20), bool(u(off + 36) & 0x20000000), u(off + 8)});
    }
    Id u(quint64 p) const {
        if (p + 4 > quint64(b.size()))
            fail("支持库数据越界");
        return qFromLittleEndian<Id>(b.constData() + p);
    }
    int address(int field) const {
        Id v = u(field);
        if (!v)
            return -1;
        for (auto s : sections) {
            if (v >= s.va && v - s.va < s.size) {
                auto pos = quint64(s.file) + v - s.va;
                if (pos < quint64(b.size()))
                    return int(pos);
            }
        }
        return -1;
    }
    Str name(int p, int limit = 256) const {
        int a = address(p);
        if (a < 0)
            return {};
        int n = 0;
        while (n < limit && a + n < b.size() && b[a + n])
            ++n;
        if (n == limit || a + n == b.size())
            return {};
        return gb(b.mid(a, n));
    }
    Str alias(int field) const {
        auto value = name(field).trimmed();
        static const QRegularExpression identifier("^[a-zA-Z_$][a-zA-Z_$0-9]*$");
        return identifier.match(value).hasMatch() ? value : Str{};
    }
    QStringList names(int field, int stride, QMap<int, Str> *aliases = nullptr) const {
        int base = address(field + 4);
        auto count = u(field);
        QStringList list;
        if (base < 0 || count > 65535 || base + quint64(count) * stride > quint64(b.size()))
            return list;
        for (Id i = 0; i < count; ++i) {
            list << name(base + i * stride);
            if (aliases) {
                auto word = alias(base + i * stride + 4);
                if (!word.isEmpty())
                    aliases->insert(i, word);
            }
        }
        return list;
    }
    // Some SDK builds register a table from the C++ data initializer. Only
    // accept stores into the public LIB_INFO fields, with the same range and
    // count checks as an on-disk table. Never call a library entry point.
    void tableInitializers(int info) {
        if (u(info + 100) || u(info + 104))
            return;
        for (const auto &s : sections) {
            if (Id(info) < s.file || Id(info) - s.file >= s.size)
                continue;
            auto base = s.va + (Id(info) - s.file);
            constantWrites(info + 84, base + 84, 56, [](Id delta) {
                switch (delta) {
                    case 0:
                    case 4:
                    case 8:
                    case 12:
                    case 16:
                    case 20:
                    case 48:
                    case 52:
                        return true;
                    default:
                        return false;
                }
            });
            break;
        }
    }
    // A few older builds leave the command table in the zero-filled tail
    // of a section. Allocate backing just for that declared SDK array.
    void commandInitializers(int field) {
        auto count = u(field), base = u(field + 4);
        if (!count || count > 8192 || !base)
            return;
        auto size = count * 36;
        auto pos = address(field + 4);
        if (pos >= 0) {
            if (size > Id(b.size() - pos))
                return;
            for (Id i = 0; i < count; ++i)
                if (!u(pos + 36 * i)) {
                    constantWrites(pos, base, size, [](Id) { return true; });
                    break;
                }
            return;
        }
        for (auto s : sections) {
            auto rel = base - s.va;
            if (base < s.va || rel < s.size || rel > s.memory || size > s.memory - rel)
                continue;
            if (b.size() > INT_MAX - int(size))
                return;
            int offset = b.size();
            sections.append({base, size, Id(offset), false, size});
            b.append(Bytes(int(size), 0));
            constantWrites(offset, base, size, [](Id) { return true; });
            break;
        }
    }
    // A CMD_INFO can itself point to an initialized-at-startup ARG_INFO
    // array. Group the published ranges per section. Only the declared
    // fields receive values, even when two tables have padding between them.
    void parameterInitializers(int field) {
        const auto count = u(field);
        const auto commands = address(field + 4);
        if (commands < 0 || count > 8192 || count * 36 > Id(b.size() - commands))
            return;
        QMap<int, QMap<Id, Id>> groups;
        for (Id i = 0; i < count; ++i) {
            auto pos = commands + int(i) * 36;
            auto n = u(pos + 28), base = u(pos + 32);
            if (n < 1 || n > 1024 || !base || (base & 3))
                continue;
            const Id length = n * 24;
            auto offset = address(pos + 32);
            if (offset >= 0) {
                if (length > Id(b.size() - offset))
                    continue;
                // In some 2.0 libraries the first entries reside on disk
                // while the rest of the same ARG_INFO array is zero-filled.
                bool incomplete = false;
                for (Id j = 0; j < n; ++j)
                    if (!u(offset + 24 * j + 12)) {
                        incomplete = true;
                        break;
                    }
                if (!incomplete)
                    continue;
            }
            for (int j = 0; j < sections.size(); ++j) {
                auto &s = sections.at(j);
                if (s.executable || base < s.va)
                    continue;
                auto rel = base - s.va;
                if (base > ~Id(0) - length)
                    continue;
                if (offset >= 0) {
                    if (rel >= s.size || length > s.size - rel || quint64(s.file) + rel != Id(offset))
                        continue;
                } else if (rel < s.size || rel > s.memory || length > s.memory - rel)
                    continue;
                // Never span the gap between an on-disk table and BSS.
                auto &last = groups[2 * j + int(offset >= 0)][base];
                last = qMax(last, base + length);
                break;
            }
        }
        constexpr Id maximum = 8 * 1024 * 1024;
        Id budget = maximum;
        for (auto group = groups.begin(); group != groups.end(); ++group) {
            auto &ranges = group.value();
            const auto section = sections.at(group.key() / 2);
            const Id start = ranges.firstKey();
            Id end = start;
            for (auto it = ranges.begin(); it != ranges.end(); ++it) {
                end = qMax(end, it.value());
                it.value() = end;
            }
            auto length = end - start;
            if (length > budget || length > Id(INT_MAX - b.size()))
                continue;
            budget -= length;
            int offset;
            if (group.key() % 2) {
                const auto absolute = quint64(section.file) + (start - section.va);
                if (absolute + length > quint64(b.size()))
                    continue;
                offset = int(absolute);
            } else {
                offset = b.size();
                b.append(Bytes(int(length), 0));
                sections.append({start, length, Id(offset), false, length});
            }
            constantWrites(offset, start, length, [&](Id delta) {
                auto next = ranges.upperBound(start + delta);
                return next != ranges.begin() && (--next).value() > start + delta;
            });
        }
    }
    // Older MSVC support libraries fill LIB_DATA_TYPE_INFO at startup.
    // Recover constants written directly to that table only. For example
    // iext 2.0 at 10001150 fills four initially empty type records. No code
    // is loaded or run. Unknown instructions invalidate the tracked values.
    void typeInitializers(int field) {
        auto count = u(field), base = u(field + 4);
        auto offset = address(field + 4);
        if (!count || count > 4096 || offset < 0 || count * 56 > Id(b.size() - offset))
            return;
        bool incomplete = false;
        for (Id j = 0; j < count; ++j) {
            auto t = offset + 56 * j;
            if (!u(t) || ((u(t + 20) & 64) && !u(t + 36)))
                incomplete = true;
        }
        if (incomplete)
            constantWrites(offset, base, count * 56, [](Id) { return true; });
    }
    template <typename Allowed> void constantWrites(int offset, Id base, Id length, Allowed allowed) {
        QMap<int, Id> writes;
        auto put = [&](Id target, std::optional<Id> value, Id width = 4) {
            auto delta = target - base;
            if (delta >= length || delta % width || !allowed(delta) || !value || !*value)
                return;
            auto pos = offset + int(delta & ~3u);
            Id shift = 8 * (delta & 3), mask = (width == 2 ? 0xffffu : ~0u) << shift;
            if (!(u(pos) & mask))
                writes[pos] = (writes.value(pos, u(pos)) & ~mask) | ((*value << shift) & mask);
        };
        for (auto &sec : sections) {
            if (!sec.executable || sec.file >= Id(b.size()))
                continue;
            int end = int(sec.file + qMin(sec.size, Id(b.size()) - sec.file));
            std::array<std::optional<Id>, 8> reg{};
            for (int pc = int(sec.file); pc <= end - 10;) {
                auto op = uchar(b.at(pc)), mod = uchar(b.at(pc + 1));
                auto r = (mod >> 3) & 7;
                if (op == 0x66 && mod == 0x89 && (uchar(b.at(pc + 2)) & 0xc7) == 5) {
                    put(u(pc + 3), reg[(uchar(b.at(pc + 2)) >> 3) & 7], 2);
                    pc += 7;
                } else if (op == 0x66 && mod == 0xa3) {
                    put(u(pc + 2), reg[0], 2);
                    pc += 6;
                } else if (op == 0x66 && mod == 0xc7 && uchar(b.at(pc + 2)) == 5) {
                    put(u(pc + 3), qFromLittleEndian<quint16>(b.constData() + pc + 7), 2);
                    pc += 9;
                } else if (op == 0x83 && (mod & 0xf8) == 0xc8 && uchar(b.at(pc + 2)) == 0xff) {
                    reg[mod & 7] = ~0u;
                    pc += 3;
                } else if (op == 0xc7 && mod == 5) {
                    put(u(pc + 2), u(pc + 6));
                    pc += 10;
                } else if ((op == 0x89 && (mod & 0xc7) == 5) || op == 0xa3) {
                    put(u(pc + (op == 0xa3 ? 1 : 2)), reg[op == 0xa3 ? 0 : r]);
                    pc += op == 0xa3 ? 5 : 6;
                } else if ((op == 0x8b && (mod & 0xc7) == 5) || op == 0xa1) {
                    int src = address(pc + (op == 0xa1 ? 1 : 2));
                    auto &v = reg[op == 0xa1 ? 0 : r];
                    if (src >= 0 && src <= b.size() - 4)
                        v = u(src);
                    else
                        v.reset();
                    pc += op == 0xa1 ? 5 : 6;
                } else if (op >= 0xb8 && op <= 0xbf) {
                    reg[op - 0xb8] = u(pc + 1);
                    pc += 5;
                } else if (op >= 0x50 && op <= 0x57) {
                    ++pc;
                } else if (op >= 0x58 && op <= 0x5f) {
                    reg[op - 0x58].reset();
                    ++pc;
                } else if (op == 0x33 && mod >= 0xc0 && (mod & 7) == r) {
                    reg[r] = 0;
                    pc += 2;
                } else {
                    reg = {};
                    ++pc;
                }
            }
        }
        for (auto it = writes.cbegin(); it != writes.cend(); ++it)
            qToLittleEndian<Id>(it.value(), b.data() + it.key());
    }
    Library load() {
        int p = 0;
        // SDK lib2.h LIB_FORMAT_VER, CMD_INFO, LIB_CONST_INFO, LIB_DATA_TYPE_INFO.
        while ((p = b.indexOf(wire::dword(20000101), p)) >= 0 && p + 140 <= b.size()) {
            Library x;
            x.guid = name(p + 4);
            x.caption = name(p + 36);
            if (key(x.guid).size() >= 30 && !x.caption.isEmpty() && u(p + 8) < 10000 &&
                u(p + 100) < 65536) {
                x.major = u(p + 8);
                x.minor = u(p + 12);
                tableInitializers(p);
                typeInitializers(p + 84);
                commandInitializers(p + 100);
                parameterInitializers(p + 100);
                x.commands = names(p + 100, 36);
                x.constants = names(p + 132, 32, &x.constantEnglish);
                x.types = names(p + 84, 56, &x.typeEnglish);
                int constants = address(p + 136);
                for (int i = 0; i < x.constants.size(); ++i) {
                    auto text = x.constants.at(i);
                    if (text.isEmpty())
                        continue;
                    int c = constants + 32 * i;
                    auto kind = u(c + 12) >> 16;
                    if (kind == 3)
                        x.constantValues[text] = name(c + 16, 32768);
                    else if (kind == 1 || kind == 2) {
                        quint64 bits = qFromLittleEndian<quint64>(b.constData() + c + 24);
                        double number;
                        std::memcpy(&number, &bits, sizeof(number));
                        if (std::isfinite(number))
                            x.constantValues[text] =
                                kind == 2 ? QJsonValue(bool(number)) : QJsonValue(number);
                    }
                }
                int labels = address(p + 96);
                for (Id i = 0; labels >= 0 && i < u(p + 92) && i < 1024; ++i) {
                    int end = b.indexOf('\0', labels);
                    if (end < labels || end - labels > 1024)
                        break;
                    x.categories << gb(b.mid(labels, end - labels));
                    labels = end + 1;
                }
                auto typeName = [&](Id type) -> Str {
                    if (type == 0x80000000)
                        return "通用型";
                    if (type == 0x80000008)
                        return "语句";
                    if (type & 0x80000000)
                        return basicType(type);
                    int index = int(type & 0xffff) - 1;
                    if (type >> 16 == 1)
                        return coreNames.section(' ', index, index);
                    return x.types.value(index);
                };
                int cmds = address(p + 104);
                for (int i = 0; i < x.commands.size(); ++i) {
                    auto entry = cmds + 36 * i;
                    auto category = u(entry + 12);
                    // eImgConverter and eCompress use category zero for
                    // public global commands with a single category.
                    auto group = qint16(category);
                    if (group == 0 && u(p + 92) == 1 && !x.commands[i].isEmpty())
                        group = 1;
                    x.group << ((category >> 16) & 0xc ? 0 : group);
                    x.help << name(entry + 8, 4096);
                    Library::Signature sig;
                    sig.english = alias(entry + 4);
                    sig.result = typeName(u(entry + 16));
                    auto state = category >> 16;
                    sig.abi.emplace();
                    sig.abi->result = u(entry + 16);
                    sig.abi->flags = state;
                    if (state & 64)
                        sig.result += "[]";
                    sig.variadic = state & 32;
                    auto n = u(entry + 28);
                    int params = address(entry + 32);
                    if (n && (n > 1024 || params < 0 || params + n * 24 > Id(b.size())))
                        continue;
                    for (Id j = 0; j < n; ++j) {
                        auto a = params + 24 * j;
                        Id flags = u(a + 20);
                        auto type = u(a + 12);
                        auto initial = qint32(u(a + 16));
                        sig.abi->parameters.append({type, flags, initial});
                        if (flags & 1) {
                            if (type == 0x80000004)
                                sig.defaults[j] = name(a + 16, 32768);
                            else if (type == 0x80000002)
                                sig.defaults[j] = bool(initial);
                            else if ((type & 0xffff00ff) == 0x80000001)
                                sig.defaults[j] = initial;
                        }
                        Str text = name(a) + " " + typeName(type);
                        sig.notes << name(a + 4, 4096);
                        if (flags & 12)
                            text += " 参考";
                        if (flags & 40)
                            text += " 数组";
                        if (flags & 3)
                            text = "[" + text + "]";
                        sig.args << text;
                    }
                    x.signatures.insert(i, sig);
                }
                int types = address(p + 88);
                for (int i = 0; i < x.types.size(); ++i) {
                    int t = types + 56 * i;
                    if (u(t + 20) & (1u << 22)) {
                        auto ne = u(t + 48);
                        int fields = address(t + 52);
                        if (fields >= 0 && ne <= 65535 && fields + ne * 28 <= Id(b.size()))
                            for (Id j = 0; j < ne; ++j) {
                                int entry = fields + 28 * j;
                                auto item = name(entry + 8);
                                auto word = alias(entry + 12);
                                if (!word.isEmpty() && !item.isEmpty())
                                    x.memberEnglish[i + 1][item] = word;
                                x.enumOrder[i + 1] << item;
                                if (!item.isEmpty())
                                    x.enums[i + 1].insert(item, qint32(u(entry + 24)));
                            }
                    }
                    auto props = x.props[i + 1] = names(t + 36, 20);
                    if (!(u(t + 20) & ((1u << 22) | 64)) && props.isEmpty()) {
                        int data = address(t + 52);
                        auto count = u(t + 48);
                        if (data >= 0 && count <= 4096 && data + count * 28 <= Id(b.size())) {
                            for (Id j = 0; j < count; ++j) {
                                int entry = data + 28 * j;
                                if (u(entry + 20) & 2) { // LES_HIDED still consumes a field ordinal.
                                    x.props[i + 1] << Str{};
                                    x.propTypes[i + 1] << Str{};
                                    continue;
                                }
                                auto item = name(entry + 8);
                                auto word = alias(entry + 12);
                                if (!item.isEmpty() && !word.isEmpty())
                                    x.memberEnglish[i + 1][item] = word;
                                x.props[i + 1] << item;
                                auto kind = typeName(u(entry));
                                if (u(entry + 4))
                                    kind += "[]";
                                x.propTypes[i + 1] << kind;
                            }
                        }
                    }
                    int fields = address(t + 40);
                    static const QStringList propertyTypes{
                        "整数型", "整数型", "双精度小数型", "逻辑型", "日期时间型", "文本型", "整数型",
                        "文本型", "文本型", "字节集",       "字节集", "字节集",     "字节集", "字体",
                        "整数型", "整数型", "文本型",       "整数型", "",           "",       "",
                        "",       "",       "字节集",       "字节集"};
                    for (int j = 0; j < props.size(); ++j) {
                        x.propTypes[i + 1]
                            << propertyTypes.value(int(u(fields + 20 * j + 12) & 0xffff) - 1000);
                        auto word = alias(fields + 20 * j + 4);
                        if (!word.isEmpty() && !props[j].isEmpty())
                            x.memberEnglish[i + 1][props[j]] = word;
                    }
                    int event = address(t + 32);
                    for (Id k = 0; event >= 0 && k < u(t + 28) && k < 4096 && event <= b.size() - 20; ++k) {
                        auto eventName = name(event);
                        x.events[i + 1].append(eventName);
                        auto state = u(event + 8);
                        auto count = u(event + 12);
                        auto entries = address(event + 16);
                        bool modern = state & 0x80000000;
                        if (modern && event > b.size() - 24)
                            break;
                        int stride = modern ? 16 : 12;
                        Library::Signature prototype;
                        if (modern)
                            prototype.result = typeName(u(event + 20));
                        else if (state & 8)
                            prototype.result = "整数型";
                        else if (state & 16)
                            prototype.result = "逻辑型";
                        if (count <= 64 && entries >= 0 && entries + count * stride <= Id(b.size())) {
                            for (Id j = 0; j < count; ++j) {
                                auto entry = entries + stride * j;
                                auto flags = u(entry + 8);
                                auto type =
                                    modern ? typeName(u(entry + 12)) : Str(flags & 1 ? "逻辑型" : "整数型");
                                auto arg = name(entry);
                                if (arg.isEmpty())
                                    arg = "参数" + Str::number(j + 1);
                                prototype.args
                                    << arg + ", " + type + ((flags & 2) && modern ? ", 参考" : "");
                            }
                        }
                        if (!prototype.result.isEmpty() || !prototype.args.isEmpty())
                            x.eventSignatures[i + 1][eventName] = prototype;
                        event += modern ? 24 : 20;
                    }
                    auto count = u(t + 12);
                    int list = address(t + 16);
                    if (list >= 0 && count <= Id(x.commands.size()) && list + 4 * count <= Id(b.size())) {
                        for (Id j = 0; j < count; ++j) {
                            auto member = u(list + 4 * j);
                            if (member < Id(x.commands.size()))
                                x.members[i + 1].append(int(member));
                        }
                    }
                }
                return x;
            }
            ++p;
        }
        fail("未找到静态 LIB_INFO");
    }
};
} // namespace
Str Library::property(int type, int index) const {
    return props.value(type).value(index - 1);
}
QVector<Library::CommandGroup> Library::commandGroups() const {
    QVector<CommandGroup> groups;
    static const QRegularExpression prefix("^[0-9]{4}");
    for (auto name : categories)
        groups.append(CommandGroup{name.remove(prefix), {}});
    if (groups.isEmpty())
        groups.append(CommandGroup{"命令", {}});
    for (int i = 0; i < commands.size(); ++i) {
        const int n = group.value(i, 1);
        if (n > 0 && n <= groups.size() && !commands.at(i).isEmpty() && commands.at(i) != "???")
            groups[n - 1].ordinals.append(i);
    }
    // Keep SDK index order and omit empty headings in the IDE and CLI.
    for (int i = groups.size() - 1; i >= 0; --i)
        if (groups.at(i).ordinals.isEmpty())
            groups.removeAt(i);
    return groups;
}

const QStringList &Library::commonEvents() {
    static const auto list =
        Str("鼠标左键被按下 鼠标左键被放开 被双击 鼠标右键被按下 鼠标右键被放开 鼠标位置被移动 获得焦点 失去焦点 按下某键 放开某键 字符输入 滚轮被滚动")
            .split(' ');
    return list;
}
Str Library::primaryEvent(const Str &type) {
    static const QMap<Str, Str> defaults{{"窗口", "创建完毕"},
                                         {"编辑框", "内容被改变"},
                                         {"超级编辑框", "内容被改变"},
                                         {"时钟", "周期事件"},
                                         {"列表框", "列表项被选择"},
                                         {"组合框", "列表项被选择"},
                                         {"日期框", "选择日期被改变"},
                                         {"月历", "选择日期被改变"},
                                         {"农历月历", "日期被选择"},
                                         {"农历日期框", "日期被选择"},
                                         {"画板", "绘画"},
                                         {"IP编辑框", "地址被改变"},
                                         {"分隔条", "被拖动"},
                                         {"卷帘式菜单", "项目被选择"},
                                         {"高级选择夹", "子夹被改变"},
                                         {"超级菜单", "被点燃"},
                                         {"树型框", "项目被选择"},
                                         {"超级列表框", "当前表项被改变"},
                                         {"菜单", "被选择"}};
    return defaults.value(type, "被单击");
}
Library::Signature Library::eventSignature(int type, const Str &event) const {
    auto recorded = eventSignatures.value(type);
    if (recorded.contains(event))
        return recorded[event];
    auto index = commonEvents().indexOf(event);
    if (index >= 0 && index <= 5)
        return {"逻辑型", {"横向位置, 整数型", "纵向位置, 整数型", "功能键状态, 整数型"}};
    if (index == 8 || index == 9)
        return {"逻辑型", {"键代码, 整数型", "功能键状态, 整数型"}};
    if (index == 10)
        return {"整数型", {"字符代码, 整数型"}};
    if (index == 11)
        return {"逻辑型", {"滚动距离, 整数型", "功能键状态, 整数型"}};
    if (event == "可否被关闭" || event == "窗口可否被关闭")
        return {"逻辑型", {}};
    if (event == "将改变子夹")
        return {"逻辑型", {"子夹索引, 整数型"}};
    if (event == "日期被悬停" || event == "日期被右击")
        return {"", {"农历年, 整数型", "农历月, 整数型", "农历日, 整数型", "是否闰月, 逻辑型"}};
    if (event == "绘画")
        return {"",
                {"重画区左边, 整数型", "重画区上边, 整数型", "重画区右边, 整数型", "重画区下边, 整数型"}};
    if (event == "托盘事件")
        return {"", {"操作类型, 整数型"}};
    if (event == "反馈事件")
        return {"整数型", {"参数一, 整数型", "参数二, 整数型"}};
    return {};
}
int Library::eventIndex(int type, const Str &name) const {
    int ix = events.value(type).indexOf(name);
    if (ix >= 0)
        return ix;
    ix = commonEvents().indexOf(name);
    return ix >= 0 ? -1 - ix : INT_MIN;
}
QStringList Library::eventNames(int type) const {
    auto names = events.value(type);
    names.append(commonEvents());
    names.removeAll("");
    names.removeDuplicates();
    return names;
}
Json Library::references(const QSet<Str> &used) const {
    auto select = [&](const QStringList &names) {
        Json o;
        for (int i = 0; i < names.size(); ++i)
            if (used.contains(names[i]))
                o[Str::number(i)] = names[i];
        return o;
    };
    Json ref;
    auto record = [&](const Str &key, const Json &entries) {
        if (!entries.isEmpty())
            ref[key] = entries;
    };
    record("命令", select(commands));
    Json typespec;
    for (auto it = signatures.cbegin(); it != signatures.cend(); ++it) {
        auto &s = it.value();
        if (!used.contains(commands.value(it.key())))
            continue;
        Json sig;
        if (!s.result.isEmpty())
            sig["返回"] = s.result;
        if (!s.english.isEmpty())
            sig["英文名"] = s.english;
        if (!s.args.isEmpty())
            sig["参数"] = List::fromStringList(s.args);
        if (s.variadic)
            sig["可变参数"] = true;
        Json defaults;
        for (auto d = s.defaults.cbegin(); d != s.defaults.cend(); ++d)
            defaults[Str::number(d.key())] = d.value();
        if (!defaults.isEmpty())
            sig["默认值"] = defaults;
        typespec[Str::number(it.key())] = sig;
    }
    record("签名", typespec);
    record("常量", select(constants));
    record("类型", select(types));
    auto aliases = [&](const QStringList &names, const QMap<int, Str> &english) {
        Json list;
        for (auto it = english.cbegin(); it != english.cend(); ++it)
            if (used.contains(names.value(it.key())))
                list[Str::number(it.key())] = it.value();
        return list;
    };
    record("类型英文名", aliases(types, typeEnglish));
    record("常量英文名", aliases(constants, constantEnglish));
    Json translated;
    for (auto it = memberEnglish.cbegin(); it != memberEnglish.cend(); ++it) {
        if (!used.contains(types.value(it.key() - 1)))
            continue;
        Json fields;
        for (auto field = it->cbegin(); field != it->cend(); ++field)
            if (used.contains(field.key()) || enums.contains(it.key()))
                fields[field.key()] = field.value();
        if (!fields.isEmpty())
            translated[Str::number(it.key())] = fields;
    }
    record("成员英文名", translated);
    Json enumeration, order;
    for (auto it = enums.cbegin(); it != enums.cend(); ++it) {
        if (!used.contains(types.value(it.key() - 1)))
            continue;
        Json values;
        for (auto entry = it->cbegin(); entry != it->cend(); ++entry)
            values[entry.key()] = entry.value();
        enumeration[Str::number(it.key())] = values;
        if (enumOrder.contains(it.key()))
            order[Str::number(it.key())] = List::fromStringList(enumOrder[it.key()]);
    }
    record("枚举", enumeration);
    record("枚举顺序", order);
    Json properties, propertyTypes;
    for (auto it = props.cbegin(); it != props.cend(); ++it) {
        if (!used.contains(types.value(it.key() - 1)))
            continue;
        auto fields = select(it.value());
        if (fields.isEmpty())
            continue;
        auto owner = Str::number(it.key());
        properties[owner] = fields;
        Json kinds;
        const auto names = propTypes.value(it.key());
        for (auto f = fields.constBegin(); f != fields.constEnd(); ++f) {
            auto type = names.value(f.key().toInt());
            if (!type.isEmpty())
                kinds[f.key()] = type;
        }
        if (!kinds.isEmpty())
            propertyTypes[owner] = kinds;
    }
    record("属性", properties);
    record("属性类型", propertyTypes);
    Json ownerMap;
    for (auto it = members.cbegin(); it != members.cend(); ++it) {
        List ids;
        for (int i : it.value())
            if (used.contains(commands.value(i)))
                ids.append(i);
        if (!ids.isEmpty())
            ownerMap[Str::number(it.key())] = ids;
    }
    record("成员命令", ownerMap);
    Json eventMap;
    for (auto it = events.cbegin(); it != events.cend(); ++it) {
        if (used.contains(types.value(it.key() - 1)) && !it.value().isEmpty())
            eventMap[Str::number(it.key())] = QJsonArray::fromStringList(it.value());
    }
    record("事件", eventMap);
    return ref;
}
void Library::applyReferences(const Json &reference) {
    auto assign = [](const Json &names, QStringList &items) {
        for (auto it = names.begin(); it != names.end(); ++it) {
            bool ok;
            int i = it.key().toInt(&ok);
            require(ok && i >= 0 && i <= 65535 && it.value().isString(), "无效的库命令或属性");
            while (items.size() <= i)
                items.append(Str{});
            items[i] = it.value().toString();
        }
    };
    assign(reference["命令"].toObject(), commands);
    auto signaturesJson = reference["签名"].toObject();
    for (auto it = signaturesJson.begin(); it != signaturesJson.end(); ++it) {
        bool ok;
        int id = it.key().toInt(&ok);
        require(ok && id >= 0 && id < commands.size() && it.value().isObject(), "支持库命令签名无效");
        auto sig = it.value().toObject();
        auto &existing = signatures[id];
        if (existing.english.isEmpty())
            existing.english = sig["英文名"].toString();
        if (existing.abi)
            continue;
        Signature s;
        s.result = sig["返回"].toString();
        s.english = existing.english;
        for (auto arg : sig["参数"].toArray())
            s.args << arg.toString();
        s.variadic = sig["可变参数"].toBool();
        auto defaults = sig["默认值"].toObject();
        for (auto d = defaults.begin(); d != defaults.end(); ++d) {
            bool valid = false;
            auto ix = d.key().toInt(&valid);
            require(valid && ix >= 0 && ix < s.args.size() &&
                        (d->isDouble() || d->isBool() || d->isString()),
                    "支持库命令默认参数无效");
            s.defaults[ix] = d.value();
        }
        signatures[id] = s;
    }
    assign(reference["常量"].toObject(), constants);
    assign(reference["类型"].toObject(), types);
    auto aliases = [](const Json &values, int count, QMap<int, Str> &english) {
        for (auto it = values.begin(); it != values.end(); ++it) {
            bool ok;
            int i = it.key().toInt(&ok);
            if (ok && i >= 0 && i < count && !english.contains(i))
                english[i] = it->toString();
        }
    };
    aliases(reference["常量英文名"].toObject(), constants.size(), constantEnglish);
    aliases(reference["类型英文名"].toObject(), types.size(), typeEnglish);
    auto translated = reference["成员英文名"].toObject();
    for (auto it = translated.begin(); it != translated.end(); ++it) {
        int type = it.key().toInt();
        if (type < 1 || type > types.size())
            continue;
        auto fields = it->toObject();
        auto &english = memberEnglish[type];
        for (auto field = fields.begin(); field != fields.end(); ++field)
            if (!english.contains(field.key()))
                english[field.key()] = field->toString();
    }
    auto enumMap = reference["枚举"].toObject();
    for (auto it = enumMap.begin(); it != enumMap.end(); ++it) {
        auto id = it.key().toInt();
        require(id > 0 && id <= types.size(), "支持库枚举类型编号无效");
        auto entries = it->toObject();
        if (enums.contains(id))
            continue;
        for (auto e = entries.begin(); e != entries.end(); ++e)
            enums[id][e.key()] = e->toInt();
        for (auto name : reference["枚举顺序"].toObject()[it.key()].toArray())
            enumOrder[id] << name.toString();
    }
    auto fields = reference["属性"].toObject();
    for (auto it = fields.begin(); it != fields.end(); ++it)
        assign(it.value().toObject(), props[it.key().toInt()]);
    auto fieldTypes = reference["属性类型"].toObject();
    for (auto it = fieldTypes.begin(); it != fieldTypes.end(); ++it) {
        bool ok = false;
        auto owner = it.key().toInt(&ok);
        require(ok && owner > 0 && owner <= types.size() && it->isObject(), "非法属性所属类型");
        auto names = props.value(owner);
        auto kinds = it->toObject();
        auto &known = propTypes[owner];
        for (auto f = kinds.begin(); f != kinds.end(); ++f) {
            int id = f.key().toInt(&ok);
            require(ok && !names.value(id).isEmpty() && f->isString(), "非法属性类型编号");
            while (known.size() <= id)
                known << Str{};
            if (known[id].isEmpty())
                known[id] = f->toString();
        }
    }
    auto owners = reference["成员命令"].toObject();
    for (auto it = owners.begin(); it != owners.end(); ++it) {
        auto &m = members[it.key().toInt()];
        for (auto v : it.value().toArray()) {
            int index = v.toInt(-1);
            require(index >= 0 && index < commands.size(), "成员命令编号越界");
            if (!m.contains(index))
                m.append(index);
        }
    }
    auto eventMap = reference["事件"].toObject();
    for (auto it = eventMap.begin(); it != eventMap.end(); ++it) {
        QStringList names;
        for (auto v : it.value().toArray())
            names << v.toString();
        events[it.key().toInt()] = names;
    }
}
Library readNpk(const Str &path, const Bytes &data);
Library dynamicVcl(const Bytes &image);
Library Library::fromFile(const Str &path) {
    auto data = readFile(path);
    if (path.endsWith(".npk", Qt::CaseInsensitive))
        return readNpk(path, data);
    Library x;
    try {
        x = Image(data).load();
    } catch (const Error &) {
        if (!data.startsWith("MZ"))
            throw;
        x = dynamicVcl(data);
        if (x.guid.isEmpty())
            throw;
    }
    x.name = QFileInfo(path).completeBaseName();
    if (key(x.guid) == "d09f2340818511d396f6aaf844c7e325")
        coreFallback(x);
    if (key(x.guid) == "af6ad80aa4244a59afb3d83ecf5173cc" && x.major == 2 && x.minor == 0) {
        auto api = nativeLibrary("iext2", x.guid);
        if (x.commands.isEmpty()) {
            x.commands = api.commands;
            x.members = api.members;
            x.group = api.group;
            x.signatures = api.signatures;
            x.categories = api.categories;
        }
        // Original 2.0 initializes the second half of the property array at startup.
        for (auto it = api.props.cbegin(); it != api.props.cend(); ++it) {
            auto &names = x.props[it.key()];
            auto &types = x.propTypes[it.key()];
            for (int i = 0; i < it->size(); ++i) {
                if (names.size() <= i)
                    names << Str{};
                if (types.size() <= i)
                    types << Str{};
                if (names[i].isEmpty())
                    names[i] = it.value()[i];
                if (types[i].isEmpty() && names[i] == it.value()[i])
                    types[i] = api.propTypes.value(it.key()).value(i);
            }
        }
    }
    return x;
}
Library Library::load(const Str &folder, const Str &name, const Str &guid) {
    struct Cached {
        Library lib;
        qint64 size, mtime;
    };
    static QMap<Str, Cached> cache;
    static QMutex mutex;
    QMutexLocker lock(&mutex);
    Str k = folder + "/" + name.toLower() + ":" + key(guid);
    Library result;
    qint64 size = -1, mtime = -1;
    if (!folder.isEmpty() && safeName(name) == name) {
        QDir d(folder);
        auto preferred = name + ".fne";
        auto files =
            QFileInfo(d.filePath(preferred)).isFile() ? QStringList{preferred} : d.entryList(QDir::Files);
        for (auto &file : files) {
            if (file.compare(name + ".fne", Qt::CaseInsensitive) != 0)
                continue;
            QFileInfo info(d.filePath(file));
            size = info.size();
            mtime = info.lastModified().toMSecsSinceEpoch();
            if (auto it = cache.constFind(k); it != cache.cend() && it->size == size && it->mtime == mtime)
                return it->lib;
            try {
                auto x = fromFile(d.filePath(file));
                if (guid.isEmpty() || key(guid) == key(x.guid))
                    result = x;
            } catch (const Error &) { /* dynamically filled or unavailable library */
            }
            break;
        }
    }
    if (result.guid.isEmpty())
        result = nativeLibrary(name, guid);
    result.name = name;
    if (name.compare("krnln", Qt::CaseInsensitive) == 0 &&
        (guid.isEmpty() || key(guid) == "d09f2340818511d396f6aaf844c7e325"))
        coreFallback(result);
    if (size >= 0 && !result.guid.isEmpty() && cache.size() < 256)
        cache[k] = {result, size, mtime};
    return result;
}
} // namespace e
