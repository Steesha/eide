#include "foreign_layout.hpp"
#include "rt_record.hpp"
#include <cerrno>
#include <cstring>
#include <memory>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#elif defined(Q_OS_MACOS)
#include <mach/mach.h>
#include <mach/mach_vm.h>
#elif defined(Q_OS_LINUX)
#include <sys/uio.h>
#include <unistd.h>
#endif

namespace e::rt {
namespace {
using Layout = const std::uint32_t *;
using Slot = Array::Slot;
thread_local i32 lastForeignError = 0;

// Imported callbacks may supply an unaligned buffer. Copy from the calling
// process only. A stale address or short read must never yield partial data.
bool readLocal(quintptr address, void *out, size_t length) {
    if (!address || !length || length - 1 > UINTPTR_MAX - address)
        return false;
#ifdef Q_OS_WIN
    SIZE_T copied = 0;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void *>(address), out, length,
                             &copied) &&
           copied == length;
#elif defined(Q_OS_MACOS)
    mach_vm_size_t copied = 0;
    return mach_vm_read_overwrite(mach_task_self(), address, length,
                                  reinterpret_cast<mach_vm_address_t>(out), &copied) == KERN_SUCCESS &&
           copied == length;
#elif defined(Q_OS_LINUX)
    iovec dest{out, length}, source{reinterpret_cast<void *>(address), length};
    return process_vm_readv(getpid(), &dest, 1, &source, 1, 0) == ssize_t(length);
#else
    Q_UNUSED(out)
    return false;
#endif
}
quintptr localAddress(i64 value) {
#if QT_POINTER_SIZE == 4
    // Allow both sign-extended and zero-extended Win32 pointer values.
    if (value < INT32_MIN || value > i64(UINT32_MAX))
        return 0;
#endif
    return quintptr(value);
}
template <class T> T localScalar(i64 address) {
    T value{};
    return readLocal(localAddress(address), &value, sizeof(value)) ? value : T{};
}
// Writes require an owned destination. A number that merely happens to
// point at a readable mapping is never sufficient.
bool writeBufferRange(char *base, size_t capacity, quintptr address, const QByteArray &data) {
    if (!base || address < quintptr(base))
        return false;
    const size_t offset = address - quintptr(base);
    if (offset >= capacity)
        return false;
    std::memmove(base + offset, data.constData(), qMin(size_t(data.size()), capacity - offset));
    return true;
}

#ifdef Q_OS_WIN
// Track only allocations made by this program through the Win32 allocator.
// The address of a moveable block is valid only between lock and unlock.
struct Block {
    size_t capacity = 0;
    char *address = nullptr;
    unsigned locks = 0;
    bool fixed = false;
};
thread_local QHash<HGLOBAL, Block> blocks;
HGLOBAL WINAPI allocateBlock(UINT flags, SIZE_T size) {
    auto handle = GlobalAlloc(flags, size);
    if (handle && size) {
        auto status = GetLastError();
        const bool fixed = !(flags & GMEM_MOVEABLE);
        blocks.insert(handle, Block{size, fixed ? reinterpret_cast<char *>(handle) : nullptr, 0, fixed});
        SetLastError(status);
    }
    return handle;
}
void *WINAPI lockBlock(HGLOBAL handle) {
    auto pointer = GlobalLock(handle);
    auto status = GetLastError();
    auto it = blocks.find(handle);
    if (pointer && it != blocks.end() && !it->fixed) {
        it->address = static_cast<char *>(pointer);
        ++it->locks;
    }
    SetLastError(status);
    return pointer;
}
BOOL WINAPI unlockBlock(HGLOBAL handle) {
    auto result = GlobalUnlock(handle);
    auto status = GetLastError();
    auto it = blocks.find(handle);
    if (it != blocks.end() && !it->fixed && it->locks && (!--it->locks || !result)) {
        it->address = nullptr;
        it->locks = 0;
    }
    SetLastError(status);
    return result;
}
HGLOBAL WINAPI freeBlock(HGLOBAL handle) {
    auto result = GlobalFree(handle);
    auto status = GetLastError();
    if (!result)
        blocks.remove(handle);
    SetLastError(status);
    return result;
}
HGLOBAL WINAPI resizeBlock(HGLOBAL handle, SIZE_T size, UINT flags) {
    auto result = GlobalReAlloc(handle, size, flags);
    auto status = GetLastError();
    if (result && blocks.contains(handle)) {
        auto prior = blocks.take(handle);
        if (!(flags & GMEM_MODIFY))
            prior.capacity = size;
        // GMEM_MODIFY may convert a fixed pointer to a movable handle.
        // Never treat the handle itself as the new data address.
        if ((flags & GMEM_MODIFY) && (flags & GMEM_MOVEABLE))
            prior.fixed = false;
        if (result != handle || (!prior.fixed && !prior.locks)) {
            prior.address = prior.fixed ? reinterpret_cast<char *>(result) : nullptr;
            prior.locks = 0;
        }
        blocks.insert(result, prior);
    }
    SetLastError(status);
    return result;
}
#endif

QByteArray bufferData(const Object *value, std::uint32_t kind) {
    return kind == abi::AnsiText ? ansiBytes(value) : bytes(value);
}
QByteArray makeBuffer(const Object *value, std::uint32_t kind) {
    auto data = bufferData(value, kind);
    if (size_t(data.size()) >= abi::maxBytes)
        error("外部命令的缓冲区过大");
    data.append(char(0)); // detaches the writable copy from the source object
    return data;
}
void writeBuffer(Object *&dest, const QByteArray &data, std::uint32_t kind) {
    const auto old = bufferData(dest, kind);
    const int capacity = data.size() - 1;
    if (old.size() == capacity && !std::memcmp(old.constData(), data.constData(), size_t(capacity)))
        return;
    const auto end = kind == abi::Bytes ? capacity : data.indexOf(char(0));
    if (end < 0)
        error("外部命令的文本成员缺少结束符");
    auto value = data.left(end);
    auto next = kind == abi::AnsiText ? fromAnsi(value) : new Text(std::move(value));
    release(dest);
    dest = next;
}
// A native text member is a pointer, whereas a source string is a
// reference-counted object. Each field gets independent writable storage for
// the duration of the call. Never follow a pointer supplied by the callee.
struct Buffers {
    std::vector<QByteArray> fields;
    std::vector<std::unique_ptr<i64[]>> cells;
    size_t cellIndex = 0;
    size_t next = 0, total = 0;
    void transferField(Slot &slot, std::uint32_t kind, char *dest, bool output) {
        char *pointer = nullptr;
        if (!output) {
            if (fields.size() >= abi::maxBytes / sizeof(QByteArray))
                error("外部命令的缓冲区过多");
            fields.emplace_back();
            if (slot.object) {
                auto &data = fields.back();
                data = makeBuffer(slot.object, kind);
                total += size_t(data.size());
                if (total > abi::maxBytes)
                    error("外部命令的缓冲区过大");
                pointer = data.data();
            }
            std::memcpy(dest, &pointer, sizeof(pointer));
            return;
        }
        if (next >= fields.size())
            error("外部命令的缓冲区数量不符");
        const auto &data = fields[next++];
        std::memcpy(&pointer, dest, sizeof(pointer));
        if (!pointer) {
            release(slot.object);
            slot.object = nullptr;
            return;
        }
        if (data.isNull() || pointer != data.constData())
            error("外部命令替换了结构成员的缓冲区地址");
        writeBuffer(slot.object, data, kind);
    }
};
void transfer(Slot &slot, Layout layout, char *bytes, bool output, Buffers &buffers) {
    switch (layout[abi::Kind]) {
        case abi::Scalar:
            if (output) {
                slot.value = 0;
                std::memcpy(&slot.value, bytes, layout[abi::Size]);
            } else
                std::memcpy(bytes, &slot.value, layout[abi::Size]);
            break;
        case abi::Boolean: {
            i32 flag = 0;
            if (output) {
                std::memcpy(&flag, bytes, sizeof(flag));
                slot.value = flag != 0;
            } else {
                flag = int(slot.value & 1);
                std::memcpy(bytes, &flag, sizeof(flag));
            }
            break;
        }
        case abi::AnsiText:
        case abi::Utf8Text:
        case abi::Bytes:
            buffers.transferField(slot, layout[abi::Kind], bytes, output);
            break;
        case abi::Reference: {
            const auto target = layout + abi::Header;
            const bool record = target[abi::Kind] == abi::Record;
            if (!output) {
                const size_t count = (target[abi::Size] + sizeof(i64) - 1) / sizeof(i64);
                buffers.total += sizeof(i64) * count;
                if (buffers.total > abi::maxBytes)
                    error("外部命令的参考成员过大");
                // Store parents before their children. Nested reference fields
                // must be visited in the same order on the return path.
                buffers.cells.emplace_back(record && !slot.object ? nullptr
                                                                  : std::make_unique<i64[]>(count));
                auto pointer = reinterpret_cast<char *>(buffers.cells.back().get());
                if (pointer)
                    transfer(slot, target, pointer, false, buffers);
                std::memcpy(bytes, &pointer, sizeof(pointer));
            } else {
                if (buffers.cellIndex >= buffers.cells.size())
                    error("外部命令的参考成员数量不符");
                auto dest = buffers.cells[buffers.cellIndex++].get();
                const void *pointer = nullptr;
                std::memcpy(&pointer, bytes, sizeof(pointer));
                // Never follow a replacement pointer to a record containing
                // further pointers. Scalar Win32 outputs may replace the cell.
                if (record && pointer && pointer != dest)
                    error("外部命令替换了参考记录的地址");
                if (!record && !pointer)
                    *dest = 0;
                else if (pointer && pointer != dest &&
                         !readLocal(quintptr(pointer), dest, target[abi::Size]))
                    error("外部命令返回的参考成员不可读");
                if (dest)
                    transfer(slot, target, reinterpret_cast<char *>(dest), true, buffers);
                if (record && !pointer) {
                    release(slot.object);
                    slot.object = nullptr;
                }
            }
            break;
        }
        case abi::Record: {
            auto record = static_cast<Record *>(slot.object);
            if (!record || record->fields.size() != layout[abi::Count])
                error("外部命令的数据类型成员不匹配");
            auto field = layout + abi::Header;
            for (auto &value : record->fields) {
                transfer(value, field, bytes + field[abi::Offset], output, buffers);
                field += field[abi::Span];
            }
            break;
        }
        case abi::Array: {
            auto array = static_cast<Array *>(slot.object);
            auto element = layout + abi::Header;
            if (!array || array->data.size() * element[abi::Size] != layout[abi::Size])
                error("外部命令的定长数组成员数与声明不符");
            for (auto &value : array->data) {
                transfer(value, element, bytes, output, buffers);
                bytes += element[abi::Size];
            }
            break;
        }
    }
}

// Runtime objects contain managed slots, never a native struct. Marshal a
// separate aligned buffer per argument, preserving aliases within one call.
struct Argument {
    Object *source;
    Layout layout;
    size_t count;
    std::vector<i64> data;
    size_t prefixWords;
    Buffers buffers;
    char *payload() { return reinterpret_cast<char *>(data.data() + prefixWords); }
    // The SDK's GetAryElementInf reads an int32 rank and one int32 size per
    // dimension immediately before element zero. Pad on the left, so even
    // a two-dimensional array keeps its native alignment. Fixed fields in
    // a record are plain C arrays and have no prefix.
    void writeDimensions(const Array &array) {
        const auto rank = i32(array.dims.size());
        auto dims = payload() - array.dims.size() * sizeof(i32);
        std::memcpy(dims - sizeof(rank), &rank, sizeof(rank));
        std::memcpy(dims, array.dims.data(), array.dims.size() * sizeof(i32));
    }
    void copy(bool output) {
        auto bytes = payload();
        if (layout[abi::Kind] == abi::Array) {
            auto array = static_cast<Array *>(source);
            if (array->data.size() != count)
                error("外部命令调用期间数组大小发生变化");
            auto element = layout + abi::Header;
            for (auto &value : array->data) {
                transfer(value, element, bytes, output, buffers);
                bytes += element[abi::Size];
            }
        } else {
            Slot slot;
            slot.object = source;
            transfer(slot, layout, bytes, output, buffers);
        }
    }
};
// A by-value byte parameter is a caller-owned copy. A DLL can return a
// pointer into its scratch bytes (as in a zero-length lstrcpynA). Keep the
// bytes, never the callee's stack slot or its write permission.
struct ByteArgument final : Text {
    using Text::Text;
    QByteArray returned;
};
struct Arguments final : Object {
    struct Output {
        Object **slot;
        std::uint32_t kind;
        QByteArray data;
    };
    std::vector<Argument> entries;
    std::vector<Output> outputs;
    static thread_local QVector<Arguments *> live;
    Arguments() { live.append(this); }
    ~Arguments() override {
        live.removeOne(this);
        for (auto &arg : entries)
            release(arg.source);
    }
    // An imported function can return its caller's buffer pointer. Its
    // backing store is valid through the enclosing expression only.
    bool write(quintptr address, const QByteArray &data) {
        for (auto &arg : entries) {
            if (arg.layout[abi::Kind] != abi::Array)
                continue;
            auto elem = arg.layout + abi::Header;
            if (elem[abi::Kind] != abi::Scalar && elem[abi::Kind] != abi::Boolean)
                continue;
            if (writeBufferRange(arg.payload(), arg.count * elem[abi::Size], address, data)) {
                arg.copy(true);
                return true;
            }
        }
        for (auto &out : outputs)
            if (out.slot && writeBufferRange(out.data.data(), size_t(out.data.size() - 1), address, data)) {
                writeBuffer(*out.slot, out.data, out.kind);
                return true;
            }
        return false;
    }
};
thread_local QVector<Arguments *> Arguments::live;
} // namespace
// Buffer conversion, COM release and destructors may all call the OS. Save
// the error on the calling thread before any of that cleanup takes place.
extern "C" void e_native_save_error() {
#ifdef Q_OS_WIN
    const auto status = GetLastError();
#else
    const auto status = errno;
#endif
    lastForeignError = i32(status);
}
extern "C" i32 e_native_last_error() {
    return lastForeignError;
}
#ifdef Q_OS_WIN
QFunctionPointer bufferApi(QFunctionPointer api, const char *name) {
    // Do not intercept a similarly named export from another DLL.
    if (std::strncmp(name, "Global", 6) ||
        api != reinterpret_cast<QFunctionPointer>(GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name)))
        return api;
    if (!std::strcmp(name, "GlobalAlloc"))
        return reinterpret_cast<QFunctionPointer>(&allocateBlock);
    if (!std::strcmp(name, "GlobalLock"))
        return reinterpret_cast<QFunctionPointer>(&lockBlock);
    if (!std::strcmp(name, "GlobalUnlock"))
        return reinterpret_cast<QFunctionPointer>(&unlockBlock);
    if (!std::strcmp(name, "GlobalFree"))
        return reinterpret_cast<QFunctionPointer>(&freeBlock);
    if (!std::strcmp(name, "GlobalReAlloc"))
        return reinterpret_cast<QFunctionPointer>(&resizeBlock);
    return api;
}
#endif
extern "C" void e_pointer_write(Object *source, i64 pointer, i64 limit, i32 terminate) {
    auto address = localAddress(pointer);
    if (!address || !limit || limit < -1)
        return;
    auto data = bytes(source);
    if (terminate)
        data.append(char(0));
    if (limit >= 0 && limit < data.size())
        data.truncate(int(limit));
    if (data.isEmpty())
        return;
    if (size_t(data.size()) > abi::maxBytes)
        error("写到内存的数据过大");
    for (auto *args : Arguments::live)
        if (args->write(address, data))
            return;
#ifdef Q_OS_WIN
    for (auto it = blocks.cbegin(); it != blocks.cend(); ++it) {
        if (!it->address || address < quintptr(it->address) ||
            address - quintptr(it->address) >= it->capacity)
            continue;
        MEMORY_BASIC_INFORMATION region{};
        if (!VirtualQuery(it->address, &region, sizeof(region)) || region.State != MEM_COMMIT ||
            region.Type != MEM_PRIVATE || region.Protect != PAGE_READWRITE)
            break;
        // An API outside the language binding may also have unlocked the
        // handle. Require both our lock and the allocator's current state.
        const auto flags = GlobalFlags(it.key());
        if (flags == GMEM_INVALID_HANDLE || (!it->fixed && !(flags & GMEM_LOCKCOUNT)))
            break;
        const size_t span = region.RegionSize - (quintptr(it->address) - quintptr(region.BaseAddress));
        const auto capacity = qMin(it->capacity, qMin(size_t(GlobalSize(it.key())), span));
        if (writeBufferRange(it->address, capacity, address, data))
            return;
    }
#endif
    error("写到内存需要当前程序持有的有效缓冲区");
}
extern "C" i32 e_pointer_integer(i64 address) {
    return localScalar<i32>(address);
}
extern "C" float e_pointer_float(i64 address) {
    return localScalar<float>(address);
}
extern "C" double e_pointer_double(i64 address) {
    return localScalar<double>(address);
}
extern "C" Object *e_pointer_bytes(i64 address, i64 length) {
    const auto start = localAddress(address);
    if (!start || length <= 0 || length > abi::maxBytes)
        return nullptr;
    QByteArray data(int(length), Qt::Uninitialized);
    if (!readLocal(start, data.data(), size_t(length)))
        return nullptr;
    return new Text(std::move(data));
}
extern "C" Object *e_pointer_text(i64 address) {
    auto start = localAddress(address);
    QByteArray data;
    // Stop at the first zero, even when it is the last accessible byte
    // before a page boundary. Decode only once, after joining GB characters.
    char block[4096];
    while (start && size_t(data.size()) < abi::maxBytes) {
        const auto size = qMin(sizeof(block) - size_t(start) % sizeof(block),
                               size_t(abi::maxBytes) - size_t(data.size()));
        if (!readLocal(start, block, size))
            return nullptr;
        auto end = static_cast<const char *>(std::memchr(block, 0, size));
        if (end) {
            data.append(block, int(end - block));
            return fromAnsi(data);
        }
        data.append(block, int(size));
        start += size;
    }
    return nullptr;
}
extern "C" Object *e_byte_argument(Object *value) {
    return value ? new ByteArgument(bytes(value)) : nullptr;
}
extern "C" Object *e_native_begin() {
    return new Arguments;
}
extern "C" void *e_native_input(Object *context, Object *value, std::uint32_t kind) {
    // A Win32 null string (e.g. 字符 (0)) requests different behavior
    // from a non-null empty literal in the profile APIs.
    if (!value && (kind & abi::nullIfUnset))
        return nullptr;
    kind &= ~abi::nullIfUnset;
    // Constants and call results have no location to write back into. Keep
    // the scratch bytes alive for a returned pointer, never a local slot.
    auto &outputs = static_cast<Arguments *>(context)->outputs;
    outputs.push_back({nullptr, kind, makeBuffer(value, kind)});
    return outputs.back().data.data();
}
extern "C" void *e_native_buffer(Object *context, Object **slot, std::uint32_t kind) {
    if (!*slot && (kind & abi::nullIfUnset))
        return nullptr;
    kind &= ~abi::nullIfUnset;
    auto &outputs = static_cast<Arguments *>(context)->outputs;
    for (auto &o : outputs)
        if (o.slot == slot && o.kind == kind)
            return o.data.data();
    outputs.push_back({slot, kind, makeBuffer(*slot, kind)});
    return outputs.back().data.data();
}
extern "C" void *e_native_arg(Object *context, Object *object, Layout layout) {
    if (!object)
        return nullptr;
    auto &args = static_cast<Arguments *>(context)->entries;
    for (auto &arg : args)
        if (arg.source == object && arg.layout == layout)
            return arg.payload();
    size_t count = 1, prefixWords = 0;
    auto width = layout[abi::Size];
    auto array = layout[abi::Kind] == abi::Array ? static_cast<Array *>(object) : nullptr;
    if (array) {
        count = array->data.size();
        if (count && (array->dims.empty() || array->dims.size() > 32))
            error("外部命令的数组维数无效");
        prefixWords = ((1 + array->dims.size()) * sizeof(i32) + sizeof(i64) - 1) / sizeof(i64);
        width = layout[abi::Header + abi::Size];
    }
    if (!count)
        return nullptr;
    if (!width || count > abi::maxBytes / width)
        error("外部命令的参数过大");
    args.push_back({retain(object),
                    layout,
                    count,
                    std::vector<i64>(prefixWords + (count * width + 7) / 8),
                    prefixWords,
                    {}});
    if (array)
        args.back().writeDimensions(*array);
    args.back().copy(false);
    return args.back().payload();
}
extern "C" void e_keep_returned_bytes(Object *argument, Object *temp, i64 result) {
    auto address = localAddress(result);
    auto owner = dynamic_cast<ByteArgument *>(argument);
    if (!owner || !address)
        return;
    auto keep = [&](const QByteArray &data) {
        auto start = quintptr(data.constData());
        if (address >= start && address - start < size_t(data.size()))
            owner->returned = data;
    };
    // Match the actual returned address, including offsets. Only retain
    // storage from the return expression, never a pointer to a local slot.
    if (auto call = dynamic_cast<Arguments *>(temp)) {
        for (auto &out : call->outputs)
            if (out.kind == abi::Bytes)
                keep(out.data);
    } else if (auto child = dynamic_cast<ByteArgument *>(temp)) {
        keep(child->returned);
    }
}
extern "C" void e_native_end(Object *context) {
    auto &args = *static_cast<Arguments *>(context);
    for (auto &arg : args.entries)
        arg.copy(true);
    for (auto &o : args.outputs)
        if (o.slot)
            writeBuffer(*o.slot, o.data, o.kind);
}
} // namespace e::rt
