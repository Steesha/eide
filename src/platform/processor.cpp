#include "../rt.hpp"
#if defined(Q_PROCESSOR_X86)
#ifdef _MSC_VER
#include <intrin.h>
#else
#include <cpuid.h>
#endif
#endif
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <sys/sysctl.h>
#endif

using namespace e::rt;
namespace {
struct Package {
    QString name, description, vendor;
    int cores = -1, threads = -1, first = -1;
    int cache[3] = {-1, -1, -1};
    void addCache(int level, int kb) {
        if (level >= 1 && level <= 3 && kb > 0)
            cache[level - 1] = qMax(cache[level - 1], kb);
    }
};
struct Architecture {
    int tag = -1, width = -1;
};
Architecture nativeArchitecture() {
#ifdef Q_OS_WIN
    // An emulated executable may see the guest instruction set through GetNativeSystemInfo.
    using Query = BOOL(WINAPI *)(HANDLE, USHORT *, USHORT *);
    const auto query =
        reinterpret_cast<Query>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "IsWow64Process2"));
    USHORT guest = 0, host = 0;
    if (query && query(GetCurrentProcess(), &guest, &host)) {
        switch (host) {
            case IMAGE_FILE_MACHINE_I386:
                return {0, 32};
            case IMAGE_FILE_MACHINE_ARMNT:
                return {5, 32};
            case IMAGE_FILE_MACHINE_AMD64:
                return {9, 64};
            case IMAGE_FILE_MACHINE_ARM64:
                return {12, 64};
        }
    }
#endif
    const auto arch = QSysInfo::currentCpuArchitecture();
    if (arch == "x86_64")
        return {9, 64};
    if (arch == "i386")
        return {0, 32};
    if (arch == "arm64")
        return {12, 64};
    if (arch == "arm")
        return {5, 32};
    if (arch.startsWith("power"))
        return {3, arch.contains("64") ? 64 : 32};
    return {-1, int(QSysInfo::WordSize)};
}
#ifdef Q_OS_WIN
using Masks = QMap<WORD, KAFFINITY>;
bool overlaps(const Masks &left, const Masks &right) {
    for (auto it = right.cbegin(); it != right.cend(); ++it)
        if (left.value(it.key()) & it.value())
            return true;
    return false;
}
QVector<Package> packages() {
    // The records returned by Windows have variable sizes. Always step by Size,
    // accounting for all the group masks of a multi-group physical package.
    QVector<Masks> sockets, cores;
    QVector<CACHE_RELATIONSHIP> caches;
    DWORD length = 0;
    GetLogicalProcessorInformationEx(RelationAll, nullptr, &length);
    if (length && length <= 16 * 1024 * 1024) {
        QByteArray data(int(length), Qt::Uninitialized);
        using Record = SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX;
        auto *begin = reinterpret_cast<Record *>(data.data());
        if (GetLogicalProcessorInformationEx(RelationAll, begin, &length) && length <= DWORD(data.size())) {
            for (DWORD pos = 0; length - pos >= offsetof(Record, Processor);) {
                const auto &r = *reinterpret_cast<const Record *>(data.constData() + pos);
                if (r.Size < offsetof(Record, Processor) || r.Size > length - pos)
                    break;
                if (r.Relationship == RelationProcessorPackage || r.Relationship == RelationProcessorCore) {
                    const size_t header =
                        offsetof(Record, Processor) + offsetof(PROCESSOR_RELATIONSHIP, GroupMask);
                    if (r.Size < header ||
                        r.Processor.GroupCount > (r.Size - header) / sizeof(GROUP_AFFINITY))
                        break;
                    Masks m;
                    for (int i = 0; i < r.Processor.GroupCount; ++i) {
                        const auto &a = r.Processor.GroupMask[i];
                        m[a.Group] |= a.Mask;
                    }
                    if (!m.isEmpty())
                        (r.Relationship == RelationProcessorCore ? cores : sockets).append(m);
                } else if (r.Relationship == RelationCache &&
                           r.Size >= offsetof(Record, Cache) + sizeof(CACHE_RELATIONSHIP)) {
                    if (r.Cache.Type == CacheData || r.Cache.Type == CacheUnified)
                        caches.append(r.Cache);
                }
                pos += r.Size;
            }
        }
    }
    QVector<Package> result;
    if (sockets.isEmpty())
        sockets.append(Masks{});
    for (const auto &s : sockets) {
        Package p;
        if (!s.isEmpty()) {
            p.threads = 0;
            for (auto it = s.cbegin(); it != s.cend(); ++it) {
                const auto mask = quint64(it.value());
                if (p.first < 0 && mask) {
                    p.first = int(qCountTrailingZeroBits(mask));
                    for (WORD group = 0; group < it.key(); ++group)
                        p.first += int(GetActiveProcessorCount(group));
                }
                p.threads += int(qPopulationCount(mask));
            }
            int count = 0;
            for (const auto &c : cores)
                if (overlaps(s, c))
                    ++count;
            if (count > 0)
                p.cores = count;
        } else {
            p.first = 0;
            p.threads = QThread::idealThreadCount();
        }
        for (const auto &c : caches)
            if (s.isEmpty() || (s.value(c.GroupMask.Group) & c.GroupMask.Mask))
                p.addCache(c.Level, int(c.CacheSize / 1024));
        if (p.first < 0)
            continue;
        QSettings cpu(
            QStringLiteral("HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\%1")
                .arg(p.first),
            QSettings::NativeFormat);
        p.name = cpu.value("ProcessorNameString").toString().trimmed();
        p.description = cpu.value("Identifier").toString().trimmed();
        p.vendor = cpu.value("VendorIdentifier").toString().trimmed();
        result.append(p);
    }
    return result;
}
int frequency(const Package &p, bool maximum) {
    struct Power {
        ULONG number, maxMHz, currentMHz, limit, maxIdle, idle;
    };
    using Query = LONG(WINAPI *)(int, void *, ULONG, void *, ULONG);
    static const auto query = []() -> Query {
        wchar_t path[MAX_PATH];
        const auto size = GetSystemDirectoryW(path, MAX_PATH);
        if (!size || size >= MAX_PATH)
            return nullptr;
        return reinterpret_cast<Query>(QLibrary::resolve(
            QString::fromWCharArray(path, int(size)) + "/powrprof.dll", "CallNtPowerInformation"));
    }();
    const auto count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (!query || count == 0 || count > 65536 || DWORD(p.first) >= count)
        return -1;
    QVector<Power> power(static_cast<int>(count));
    constexpr int processorInformation = 11;
    if (query(processorInformation, nullptr, 0, power.data(), ULONG(count * sizeof(Power))) != 0)
        return -1;
    const auto &value = power[p.first];
    const auto mhz = maximum ? value.maxMHz : value.currentMHz;
    return mhz && mhz <= INT_MAX ? int(mhz) : -1;
}
BOOL CALLBACK appendLanguage(LPWSTR language, LONG_PTR context) {
    if (language && *language)
        reinterpret_cast<QStringList *>(context)->append(QString::fromWCharArray(language));
    return TRUE;
}
#elif defined(Q_OS_MACOS)
qint64 number(const char *name) {
    quint64 value = 0;
    size_t size = sizeof(value);
    if (sysctlbyname(name, &value, &size, nullptr, 0) != 0 || (size != 4 && size != 8))
        return -1;
    return qint64(value);
}
QString label(const char *name) {
    char value[512] = {};
    size_t size = sizeof(value);
    return sysctlbyname(name, value, &size, nullptr, 0) == 0
               ? QString::fromUtf8(value, int(strnlen(value, size))).trimmed()
               : QString();
}
QVector<Package> packages() {
    const int count = qBound(1, int(number("hw.packages")), 1024);
    Package p;
    p.name = label("machdep.cpu.brand_string");
    p.vendor = label("machdep.cpu.vendor");
    if (p.vendor.isEmpty() && p.name.startsWith("Apple "))
        p.vendor = "Apple";
    const auto family = number("machdep.cpu.family"), model = number("machdep.cpu.model"),
               step = number("machdep.cpu.stepping");
    if (family >= 0 && model >= 0 && step >= 0)
        p.description = QString("x86 Family %1 Model %2 Stepping %3").arg(family).arg(model).arg(step);
    const auto physical = number("hw.physicalcpu"), logical = number("hw.logicalcpu");
    if (physical >= count)
        p.cores = int(physical / count);
    if (logical >= count)
        p.threads = int(logical / count);
    p.addCache(1, int(number("hw.l1dcachesize") / 1024));
    p.addCache(2, int(number("hw.l2cachesize") / 1024));
    p.addCache(3, int(number("hw.l3cachesize") / 1024));
    return QVector<Package>(count, p);
}
int frequency(const Package &, bool maximum) {
    const auto hz = number(maximum ? "hw.cpufrequency_max" : "hw.cpufrequency");
    return hz >= 1000000 ? int(hz / 1000000) : -1;
}
#elif defined(Q_OS_LINUX)
QString readLine(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(file.readLine(4096)).trimmed();
}
QString cpuPath(int id) {
    return QString("/sys/devices/system/cpu/cpu%1/").arg(id);
}
QVector<Package> packages() {
    struct Layout {
        Package p;
        QSet<int> cores;
    };
    QMap<int, Layout> layouts;
    const QDir sys("/sys/devices/system/cpu");
    for (const auto &entry : sys.entryList({"cpu[0-9]*"}, QDir::Dirs, QDir::Name)) {
        bool ok = false;
        const int id = entry.mid(3).toInt(&ok);
        if (!ok)
            continue;
        const auto base = cpuPath(id);
        if (readLine(base + "online") == "0")
            continue;
        const int socket = readLine(base + "topology/physical_package_id").toInt();
        auto &layout = layouts[socket];
        auto &p = layout.p;
        if (p.first < 0 || id < p.first)
            p.first = id;
        p.threads = qMax(p.threads, 0) + 1;
        const int core = readLine(base + "topology/core_id").toInt(&ok);
        if (ok && core >= 0)
            layout.cores.insert(core);
        const QDir cache(base + "cache");
        for (const auto &index : cache.entryList({"index*"}, QDir::Dirs)) {
            const auto path = cache.filePath(index) + "/";
            const auto type = readLine(path + "type");
            if (type != "Data" && type != "Unified")
                continue;
            const auto size = readLine(path + "size");
            if (size.endsWith('K') || size.endsWith('M'))
                p.addCache(readLine(path + "level").toInt(),
                           size.chopped(1).toInt() * (size.endsWith('M') ? 1024 : 1));
        }
    }
    if (layouts.isEmpty()) {
        auto &p = layouts[0].p;
        p.first = 0;
        p.threads = QThread::idealThreadCount();
    }
    QMap<int, Package *> leaders;
    for (auto &layout : layouts) {
        if (!layout.cores.isEmpty())
            layout.p.cores = layout.cores.size();
        leaders.insert(layout.p.first, &layout.p);
    }
    QFile info("/proc/cpuinfo");
    if (info.open(QIODevice::ReadOnly)) {
        Package *p = nullptr;
        while (true) {
            const auto line = info.readLine(65536);
            if (line.isEmpty())
                break;
            const int sep = line.indexOf(':');
            if (sep < 0)
                continue;
            const auto key = line.left(sep).trimmed();
            const auto value = QString::fromUtf8(line.mid(sep + 1)).trimmed();
            if (key == "processor")
                p = leaders.value(value.toInt());
            if (!p)
                continue;
            if (key == "model name")
                p->name = value;
            if (key == "vendor_id")
                p->vendor = value;
            if (key == "cpu family")
                p->description = "x86 Family " + value;
            if (key == "model")
                p->description += " Model " + value;
            if (key == "stepping")
                p->description += " Stepping " + value;
        }
    }
    QVector<Package> out;
    for (const auto &layout : layouts)
        out.append(layout.p);
    return out;
}
int frequency(const Package &p, bool maximum) {
    const auto base = cpuPath(p.first) + "cpufreq/";
    const auto khz = readLine(base + (maximum ? "cpuinfo_max_freq" : "scaling_cur_freq")).toLongLong();
    return khz >= 1000 ? int(khz / 1000) : -1;
}
#else
QVector<Package> packages() {
    Package p;
    p.threads = QThread::idealThreadCount();
    return {p};
}
int frequency(const Package &, bool) {
    return -1;
}
#endif

const Package *packageAt(int index) {
    static const auto layout = packages();
    return index > 0 && index <= layout.size() ? &layout[index - 1] : nullptr;
}
} // namespace

extern "C" {
i32 e_cpu_signature(i32 *version, i32 *features) {
    *version = *features = 0;
#if defined(Q_PROCESSOR_X86) && defined(_MSC_VER)
    int info[4];
    __cpuid(info, 0);
    if (info[0] < 1)
        return 0;
    __cpuidex(info, 1, 0);
    *version = info[0];
    *features = info[3];
    return 1;
#elif defined(Q_PROCESSOR_X86)
    unsigned a, b, c, d;
    if (!__get_cpuid(1, &a, &b, &c, &d))
        return 0;
    *version = i32(a);
    *features = i32(d);
    return 1;
#else
    return 0;
#endif
}
i32 e_cpu_info(i32 index, Object **name, Object **description, Object **vendor) {
    const auto p = packageAt(index);
    const auto arch = QSysInfo::currentCpuArchitecture();
    replace(name, p ? (p->name.isEmpty() ? arch : p->name) : QString());
    replace(description, p ? (p->description.isEmpty() ? arch : p->description) : QString());
    replace(vendor, p ? p->vendor : QString());
    return p != nullptr;
}
i32 e_cpu_layout(i32 index, i32 *arch, i32 *width, i32 *cores, i32 *threads, i32 *l1, i32 *l2, i32 *l3) {
    const auto p = packageAt(index);
    const auto cpu = p ? nativeArchitecture() : Architecture{};
    if (arch)
        *arch = cpu.tag;
    if (width)
        *width = cpu.width;
    if (cores)
        *cores = p ? p->cores : -1;
    if (threads)
        *threads = p ? p->threads : -1;
    if (l1)
        *l1 = p ? p->cache[0] : -1;
    if (l2)
        *l2 = p ? p->cache[1] : -1;
    if (l3)
        *l3 = p ? p->cache[2] : -1;
    return p != nullptr;
}
i32 e_cpu_mhz(i32 index, i32 maximum) {
    const auto p = packageAt(index);
    return p ? frequency(*p, maximum != 0) : -1;
}
Object *e_ui_languages() {
    QStringList languages;
#ifdef Q_OS_WIN
    EnumUILanguagesW(appendLanguage, MUI_LANGUAGE_NAME, reinterpret_cast<LONG_PTR>(&languages));
#else
    languages = QLocale::system().uiLanguages();
#endif
    languages.removeDuplicates();
    return text(languages.join("\r\n"));
}
} // extern "C"
