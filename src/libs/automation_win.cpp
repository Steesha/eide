#include "automation.hpp"
#include "fonts.hpp"
#include <qt_windows.h>
#include <oleacc.h>
#include <oleauto.h>
#include <olectl.h>
#include <wbemidl.h>
#include <cstring>
#include <memory>
#include <wrl/client.h>

namespace e::rt::automation {
using Microsoft::WRL::ComPtr;

namespace {
struct Apartment;
thread_local Apartment *currentApartment = nullptr;
struct Apartment {
    HRESULT status = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    // StdPicture can refuse GIT registration. An OLE picture and its GDI
    // handle must remain alive in the apartment that supplied the handle.
    struct LocalPicture {
        QWeakPointer<DispatchRef> owner;
        ComPtr<IDispatch> object;
    };
    QHash<const DispatchRef *, LocalPicture> pictures;
    // The language also exposes numeric COM references for legacy callers.
    // Each entry owns exactly the references handed out on this thread.
    QHash<quintptr, std::vector<ComPtr<IUnknown>>> interfaces;
    Apartment() { currentApartment = this; }
    ~Apartment() {
        currentApartment = nullptr;
        interfaces.clear();
        pictures.clear();
        if (SUCCEEDED(status))
            CoUninitialize();
    }
    void remember(const DispatchPtr &ref, const ComPtr<IDispatch> &object) {
        // A different apartment may have released the last language copy.
        for (auto it = pictures.begin(); it != pictures.end();)
            if (it->owner.isNull())
                it = pictures.erase(it);
            else
                ++it;
        pictures.insert(ref.data(), {ref.toWeakRef(), object});
    }
};
HRESULT initialize() {
    thread_local Apartment apartment;
    return apartment.status == RPC_E_CHANGED_MODE ? S_OK : apartment.status;
}
HRESULT loadPicture(const QByteArray &image, ComPtr<IPicture> &picture) {
    if (image.isEmpty())
        return E_INVALIDARG;
    ComPtr<IStream> stream;
    auto hr = CreateStreamOnHGlobal(nullptr, TRUE, &stream);
    ULONG written = 0;
    if (SUCCEEDED(hr))
        hr = stream->Write(image.constData(), ULONG(image.size()), &written);
    if (SUCCEEDED(hr) && written != ULONG(image.size()))
        hr = STG_E_WRITEFAULT;
    if (SUCCEEDED(hr))
        hr = stream->Seek({}, STREAM_SEEK_SET, nullptr);
    if (SUCCEEDED(hr))
        hr = OleLoadPicture(stream.Get(), image.size(), FALSE, IID_PPV_ARGS(&picture));
    return hr;
}
HRESULT savePicture(IPicture *picture, QByteArray &image) {
    ComPtr<IStream> stream;
    auto hr = CreateStreamOnHGlobal(nullptr, TRUE, &stream);
    LONG size = 0;
    if (SUCCEEDED(hr))
        hr = picture->SaveAsFile(stream.Get(), TRUE, &size);
    if (SUCCEEDED(hr) && (size < 0 || size > 256 * 1024 * 1024))
        hr = DISP_E_OVERFLOW;
    if (SUCCEEDED(hr))
        hr = stream->Seek({}, STREAM_SEEK_SET, nullptr);
    if (SUCCEEDED(hr)) {
        image.resize(size);
        ULONG readSize = 0;
        hr = stream->Read(image.data(), ULONG(size), &readSize);
        if (SUCCEEDED(hr) && readSize != ULONG(size))
            hr = STG_E_READFAULT;
    }
    return hr;
}
QString asString(BSTR s) {
    return s ? QString::fromWCharArray(s, int(SysStringLen(s))) : QString{};
}
BSTR asBstr(const QString &s) {
    return SysAllocStringLen(reinterpret_cast<const OLECHAR *>(s.utf16()), UINT(s.size()));
}
struct ScopedVariant : VARIANT {
    ScopedVariant() { VariantInit(this); }
    ~ScopedVariant() { VariantClear(this); }
    Q_DISABLE_COPY(ScopedVariant)
};
struct Exception : EXCEPINFO {
    Exception() : EXCEPINFO{} {}
    ~Exception() {
        SysFreeString(bstrSource);
        SysFreeString(bstrDescription);
        SysFreeString(bstrHelpFile);
    }
};
bool failed(Automation *self, HRESULT status, const QString &operation = {}, const QString &detail = {}) {
    if (SUCCEEDED(status)) {
        self->lastError.clear();
        return false;
    }
    auto msg = detail.trimmed();
    if (msg.isEmpty()) {
        wchar_t buf[512]{};
        auto count = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                                    DWORD(status), 0, buf, 512, nullptr);
        msg = QString::fromWCharArray(buf, int(count)).trimmed();
    }
    self->lastError =
        (operation + "  0x" + QString::number(quint32(status), 16).rightJustified(8, '0') + "  " + msg)
            .trimmed();
    return true;
}
} // namespace

// Use the global interface table so copies held by managed arrays or other
// Easy Language threads never dereference an interface from another apartment.
struct DispatchRef {
    ComPtr<IGlobalInterfaceTable> table;
    DWORD cookie = 0;
    IID native = IID_IDispatch;
    QByteArray pictureData;
    ~DispatchRef() {
        if (!pictureData.isEmpty() && currentApartment)
            currentApartment->pictures.remove(this);
        if (cookie && SUCCEEDED(initialize()))
            table->RevokeInterfaceFromGlobal(cookie);
    }
    static HRESULT keep(IUnknown *object, DispatchPtr &out, bool allowStream = false) {
        out.clear();
        if (!object)
            return S_OK;
        ComPtr<IDispatch> disp;
        ComPtr<IStream> stream;
        HRESULT hr = object->QueryInterface(IID_PPV_ARGS(&disp));
        if (hr == E_NOINTERFACE && allowStream)
            hr = object->QueryInterface(IID_PPV_ARGS(&stream));
        if (FAILED(hr))
            return hr;
        auto ref = DispatchPtr::create();
        if (stream)
            ref->native = IID_IStream;
        ComPtr<IAccessible> accessible;
        if (allowStream && disp && SUCCEEDED(disp.As(&accessible)))
            ref->native = __uuidof(IAccessible);
        hr = CoCreateInstance(CLSID_StdGlobalInterfaceTable, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&ref->table));
        if (SUCCEEDED(hr)) {
            DWORD cookie = 0;
            IUnknown *source = disp.Get();
            if (stream)
                source = stream.Get();
            if (accessible)
                source = accessible.Get();
            hr = ref->table->RegisterInterfaceInGlobal(source, ref->native, &cookie);
            if (SUCCEEDED(hr))
                ref->cookie = cookie;
        }
        if (FAILED(hr) && disp && currentApartment) {
            // Only IPicture has a portable snapshot. Never pass a raw COM
            // pointer between apartments when another registration fails.
            ComPtr<IPicture> picture;
            if (FAILED(disp.As(&picture)))
                return hr;
            hr = savePicture(picture.Get(), ref->pictureData);
            if (FAILED(hr))
                return hr;
            if (ref->pictureData.isEmpty())
                return STG_E_READFAULT;
            ref->table.Reset();
            currentApartment->remember(ref, disp);
        }
        if (SUCCEEDED(hr))
            out = std::move(ref);
        return hr;
    }
};
namespace {
HRESULT resolve(const DispatchPtr &ref, ComPtr<IDispatch> &result) {
    if (!ref)
        return E_POINTER;
    if (ref->native == IID_IStream)
        return E_NOINTERFACE;
    auto hr = initialize();
    if (FAILED(hr))
        return hr;
    if (!ref->pictureData.isEmpty()) {
        auto &pictures = currentApartment->pictures;
        auto it = pictures.constFind(ref.data());
        if (it != pictures.cend() && !it->owner.isNull()) {
            result = it->object;
            return S_OK;
        }
        ComPtr<IPicture> picture;
        hr = loadPicture(ref->pictureData, picture);
        if (SUCCEEDED(hr))
            hr = picture.As(&result);
        if (SUCCEEDED(hr))
            currentApartment->remember(ref, result);
        return hr;
    }
    return ref->table->GetInterfaceFromGlobal(ref->cookie, IID_PPV_ARGS(&result));
}
// A stream returned by ole32 is not an IDispatch. Fetch the registered
// interface for this apartment without substituting its identity pointer.
HRESULT resolveNative(const DispatchPtr &ref, ComPtr<IUnknown> &result) {
    auto hr = initialize();
    if (FAILED(hr) || !ref)
        return hr;
    if (!ref->pictureData.isEmpty()) {
        ComPtr<IDispatch> disp;
        hr = resolve(ref, disp);
        if (SUCCEEDED(hr))
            result = disp;
        return hr;
    }
    return ref->table->GetInterfaceFromGlobal(ref->cookie, ref->native,
                                              reinterpret_cast<void **>(result.GetAddressOf()));
}
struct ForeignInterface final : Object {
    ComPtr<IUnknown> value;
};
HRESULT classId(QString name, const QString &path, CLSID &id) {
    name = name.trimmed();
    if (name.isEmpty() || name.contains(QChar::Null))
        return E_INVALIDARG;
    if (!path.isEmpty()) {
        ComPtr<ITypeLib> lib;
        auto absolute = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
        auto hr = LoadTypeLibEx(reinterpret_cast<LPCOLESTR>(absolute.utf16()), REGKIND_NONE, &lib);
        if (FAILED(hr))
            return hr;
        for (UINT i = 0; i < lib->GetTypeInfoCount(); ++i) {
            TYPEKIND kind;
            if (FAILED(lib->GetTypeInfoType(i, &kind)) || kind != TKIND_COCLASS)
                continue;
            BSTR title = nullptr;
            if (FAILED(lib->GetDocumentation(INT(i), &title, nullptr, nullptr, nullptr)))
                continue;
            bool match = asString(title).compare(name.section('.', -1), Qt::CaseInsensitive) == 0;
            SysFreeString(title);
            if (!match)
                continue;
            ComPtr<ITypeInfo> info;
            if (FAILED(hr = lib->GetTypeInfo(i, &info)))
                return hr;
            TYPEATTR *attr = nullptr;
            if (FAILED(hr = info->GetTypeAttr(&attr)))
                return hr;
            id = attr->guid;
            info->ReleaseTypeAttr(attr);
            return S_OK;
        }
    }
    auto text = reinterpret_cast<LPCOLESTR>(name.utf16());
    return name.startsWith('{') ? CLSIDFromString(text, &id) : CLSIDFromProgID(text, &id);
}
bool activate(Automation *self, const QString &name, const QString &library, bool active) {
    CLSID id{};
    auto hr = initialize();
    if (SUCCEEDED(hr))
        hr = classId(name, library, id);
    ComPtr<IUnknown> object;
    if (SUCCEEDED(hr)) {
        if (active)
            hr = GetActiveObject(id, nullptr, &object);
        else
            hr = CoCreateInstance(id, nullptr, CLSCTX_INPROC_SERVER | CLSCTX_LOCAL_SERVER,
                                  IID_PPV_ARGS(&object));
    }
    if (SUCCEEDED(hr))
        hr = DispatchRef::keep(object.Get(), self->ref);
    if (!failed(self, hr, name))
        return true;
    self->ref.clear();
    return false;
}

VARTYPE arrayType(Element t) {
    switch (t) {
        case Octet:
            return VT_UI1;
        case Int16:
            return VT_I2;
        case Int32:
            return VT_I4;
        case Int64:
            return VT_I8;
        case Single:
            return VT_R4;
        case Double:
            return VT_R8;
        case Chars:
            return VT_BSTR;
        case Truth:
            return VT_BOOL;
        case Day:
            return VT_DATE;
        case Dispatch:
            return VT_DISPATCH;
        case ErrorCode:
            return VT_ERROR;
        default:
            return VT_VARIANT;
    }
}
Element arrayElement(VARTYPE type) {
    switch (type) {
        case VT_UI1:
            return Octet;
        case VT_I2:
            return Int16;
        case VT_I4:
        case VT_INT:
            return Int32;
        case VT_I8:
            return Int64;
        case VT_R4:
            return Single;
        case VT_R8:
            return Double;
        case VT_BSTR:
            return Chars;
        case VT_BOOL:
            return Truth;
        case VT_DATE:
            return Day;
        case VT_DISPATCH:
        case VT_UNKNOWN:
            return Dispatch;
        case VT_ERROR:
            return ErrorCode;
        default:
            return Any;
    }
}
HRESULT toVariant(const Value &v, VARIANT &out, int depth = 0) {
    if (depth > maxDepth)
        return DISP_E_OVERFLOW;
    if (v.element != Scalar) {
        const auto type = arrayType(v.element);
        out.parray = SafeArrayCreateVector(type, 0, ULONG(v.count()));
        if (!out.parray)
            return E_OUTOFMEMORY;
        out.vt = VT_ARRAY | type;
        if (v.element == Octet && v.count()) {
            void *data = nullptr;
            auto hr = SafeArrayAccessData(out.parray, &data);
            if (FAILED(hr))
                return hr;
            std::memcpy(data, v.octets.constData(), size_t(v.count()));
            return SafeArrayUnaccessData(out.parray);
        }
        for (LONG i = 0; i < v.count(); ++i) {
            ScopedVariant item;
            auto hr = toVariant(v.members.at(i), item, depth + 1);
            if (FAILED(hr))
                return hr;
            void *ptr = &item;
            if (type != VT_VARIANT) {
                if (type != item.vt && FAILED(hr = VariantChangeType(&item, &item, 0, type)))
                    return hr;
                ptr = &item.bVal;
                if (type == VT_BSTR)
                    ptr = item.bstrVal;
                if (type == VT_DISPATCH)
                    ptr = item.pdispVal;
            }
            if (FAILED(hr = SafeArrayPutElement(out.parray, &i, ptr)))
                return hr;
        }
        return S_OK;
    }
    switch (v.kind) {
        case Empty:
            out.vt = VT_EMPTY;
            break;
        case Logical:
            out.vt = VT_BOOL;
            out.boolVal = v.scalar.toBool() ? VARIANT_TRUE : VARIANT_FALSE;
            break;
        case String:
            out.vt = VT_BSTR;
            out.bstrVal = asBstr(v.scalar.toString());
            if (!out.bstrVal)
                return E_OUTOFMEMORY;
            break;
        case Calendar:
            out.vt = VT_DATE;
            out.date = v.scalar.toDouble();
            break;
        case ErrorValue:
            out.vt = VT_ERROR;
            out.scode = v.scalar.toInt();
            break;
        case ObjectValue: {
            ComPtr<IDispatch> disp;
            if (v.dispatch) {
                auto hr = resolve(v.dispatch, disp);
                if (FAILED(hr))
                    return hr;
            }
            out.vt = VT_DISPATCH;
            out.pdispVal = disp.Detach();
            break;
        }
        case Numeric:
            switch (v.scalar.userType()) {
                case QMetaType::UChar:
                    out.vt = VT_UI1;
                    out.bVal = BYTE(v.scalar.toUInt());
                    break;
                case QMetaType::Short:
                    out.vt = VT_I2;
                    out.iVal = SHORT(v.scalar.toInt());
                    break;
                case QMetaType::Int:
                    out.vt = VT_I4;
                    out.lVal = v.scalar.toInt();
                    break;
                case QMetaType::UInt:
                    out.vt = VT_UI4;
                    out.ulVal = v.scalar.toUInt();
                    break;
                case QMetaType::LongLong:
                    out.vt = VT_I8;
                    out.llVal = v.scalar.toLongLong();
                    break;
                case QMetaType::ULongLong:
                    out.vt = VT_UI8;
                    out.ullVal = v.scalar.toULongLong();
                    break;
                case QMetaType::Float:
                    out.vt = VT_R4;
                    out.fltVal = v.scalar.toFloat();
                    break;
                default:
                    out.vt = VT_R8;
                    out.dblVal = v.scalar.toDouble();
                    break;
            }
            break;
        default:
            return DISP_E_TYPEMISMATCH;
    }
    return S_OK;
}
HRESULT fromVariant(const VARIANT &raw, Value &out, int depth = 0) {
    if (depth > maxDepth)
        return DISP_E_OVERFLOW;
    if (raw.vt & VT_BYREF) {
        ScopedVariant copy;
        auto hr = VariantCopyInd(&copy, const_cast<VARIANT *>(&raw));
        return FAILED(hr) ? hr : fromVariant(copy, out, depth + 1);
    }
    if (raw.vt & VT_ARRAY) {
        auto *a = raw.parray;
        if (!a || SafeArrayGetDim(a) != 1)
            return DISP_E_TYPEMISMATCH;
        LONG lo = 0, hi = -1;
        auto hr = SafeArrayGetLBound(a, 1, &lo);
        if (SUCCEEDED(hr))
            hr = SafeArrayGetUBound(a, 1, &hi);
        if (FAILED(hr))
            return hr;
        const auto count = qint64(hi) - lo + 1;
        const auto type = VARTYPE(raw.vt & VT_TYPEMASK);
        if (count < 0 || count > INT_MAX || !out.resize(arrayElement(type), int(count)))
            return DISP_E_OVERFLOW;
        if (out.element == Octet && count) {
            void *data = nullptr;
            if (FAILED(hr = SafeArrayAccessData(a, &data)))
                return hr;
            std::memcpy(out.octets.data(), data, size_t(count));
            return SafeArrayUnaccessData(a);
        }
        for (int index = 0; index < count; ++index) {
            auto i = lo + index;
            ScopedVariant item;
            void *ptr = &item;
            if (type != VT_VARIANT) {
                if (type != VT_DECIMAL && SafeArrayGetElemsize(a) > sizeof(item.llVal))
                    return DISP_E_BADVARTYPE;
                ptr = type == VT_DECIMAL ? static_cast<void *>(&item.decVal)
                                         : static_cast<void *>(&item.bVal);
            }
            if (FAILED(hr = SafeArrayGetElement(a, &i, ptr)))
                return hr;
            if (type != VT_VARIANT)
                item.vt = type;
            Value member;
            if (FAILED(hr = fromVariant(item, member, depth + 1)))
                return hr;
            if (!out.put(index + 1, member))
                return DISP_E_TYPEMISMATCH;
        }
        return S_OK;
    }
    switch (raw.vt) {
        case VT_EMPTY:
        case VT_NULL:
            out = {};
            return S_OK;
        case VT_BOOL:
            out = {Logical, raw.boolVal != VARIANT_FALSE};
            return S_OK;
        case VT_BSTR:
            out = {String, asString(raw.bstrVal)};
            return S_OK;
        case VT_DATE:
            out = {Calendar, raw.date};
            return S_OK;
        case VT_ERROR:
            out = {ErrorValue, int(raw.scode)};
            return S_OK;
        case VT_UNKNOWN:
        case VT_DISPATCH:
            out.kind = ObjectValue;
            return DispatchRef::keep(raw.vt == VT_UNKNOWN ? raw.punkVal : raw.pdispVal, out.dispatch);
        case VT_I1:
            out = {Numeric, int(raw.cVal)};
            return S_OK;
        case VT_UI1:
            out = {Numeric, QVariant::fromValue(quint8(raw.bVal))};
            return S_OK;
        case VT_I2:
            out = {Numeric, QVariant::fromValue(qint16(raw.iVal))};
            return S_OK;
        case VT_UI2:
            out = {Numeric, int(raw.uiVal)};
            return S_OK;
        case VT_INT:
        case VT_I4:
            out = {Numeric, int(raw.lVal)};
            return S_OK;
        case VT_UINT:
        case VT_UI4:
            out = {Numeric, uint(raw.ulVal)};
            return S_OK;
        case VT_I8:
            out = {Numeric, qlonglong(raw.llVal)};
            return S_OK;
        case VT_UI8:
            out = {Numeric, qulonglong(raw.ullVal)};
            return S_OK;
        case VT_R4:
            out = {Numeric, QVariant::fromValue(float(raw.fltVal))};
            return S_OK;
        case VT_R8:
            out = {Numeric, raw.dblVal};
            return S_OK;
        case VT_CY:
        case VT_DECIMAL: {
            ScopedVariant v;
            auto hr = VariantChangeType(&v, &raw, 0, VT_R8);
            if (SUCCEEDED(hr))
                out = {Numeric, v.dblVal};
            return hr;
        }
        default:
            return DISP_E_BADVARTYPE;
    }
}

struct Arguments {
    std::vector<VARIANT> values;
    explicit Arguments(int count) : values(size_t(count)) {}
    ~Arguments() {
        for (auto &v : values)
            VariantClear(&v);
    }
    Q_DISABLE_COPY(Arguments)
};
// VARIANT* parameters use a contiguous span, not a SAFEARRAY and not
// an array of managed object pointers. Keep the language object alive
// until the caller has imported each result and cleared the native span.
struct ForeignVariants final : Object {
    Object *source;
    Array *array;
    Arguments args;
    ForeignVariants(Object *value, Array *items)
        : source(retain(value)), array(items), args(items ? int(items->data.size()) : 1) {}
    ~ForeignVariants() override { release(source); }
    Variant *item(size_t i) const {
        auto result = dynamic_cast<Variant *>(array ? array->data[i].object : source);
        if (!result)
            error("外部命令需要有效的变体型变量");
        return result;
    }
};
Value invoke(Automation *self, Object *member, WORD mode, int count, const void *const *args,
             const i32 *tags, bool discard = false) {
    const auto name = str(member);
    ComPtr<IDispatch> disp;
    if (failed(self, resolve(self->ref, disp), name))
        return {};
    DISPID slot = DISPID_VALUE;
    if (!name.isEmpty()) {
        if (name.contains(QChar::Null)) {
            failed(self, E_INVALIDARG, name);
            return {};
        }
        LPOLESTR id = const_cast<LPOLESTR>(reinterpret_cast<LPCOLESTR>(name.utf16()));
        auto hr = disp->GetIDsOfNames(IID_NULL, &id, 1, LOCALE_USER_DEFAULT, &slot);
        if (failed(self, hr, name))
            return {};
    }
    const bool put = mode == DISPATCH_PROPERTYPUT;
    if (put && !count) {
        failed(self, DISP_E_BADPARAMCOUNT, name);
        return {};
    }
    Arguments values(count);
    // IDispatch receives values in reverse order, including the assigned
    // property value in rgvarg[0]. Explicitly omitted arguments keep a slot.
    for (int i = 0; i < count; ++i) {
        auto &target = values.values[size_t(count - i - 1)];
        if (!args[i]) {
            target.vt = VT_ERROR;
            target.scode = DISP_E_PARAMNOTFOUND;
            continue;
        }
        Value item;
        if (!read(args[i], tags[i], item)) {
            failed(self, DISP_E_TYPEMISMATCH, name);
            return {};
        }
        if (failed(self, toVariant(item, target), name))
            return {};
    }
    DISPID property = DISPID_PROPERTYPUT;
    DISPPARAMS params{count ? values.values.data() : nullptr, put ? &property : nullptr, UINT(count),
                      put ? 1u : 0u};
    ScopedVariant result;
    Exception exception;
    UINT badIndex = 0;
    auto call = [&](WORD flags) {
        return disp->Invoke(slot, IID_NULL, LOCALE_USER_DEFAULT, flags, &params,
                            put || discard ? nullptr : &result, &exception, &badIndex);
    };
    auto hr = call(mode);
    if (put && values.values[0].vt == VT_DISPATCH &&
        (hr == DISP_E_MEMBERNOTFOUND || hr == DISP_E_TYPEMISMATCH))
        hr = call(DISPATCH_PROPERTYPUTREF);
    if (hr == DISP_E_EXCEPTION && exception.pfnDeferredFillIn)
        exception.pfnDeferredFillIn(&exception);
    if (failed(self, hr, name, asString(exception.bstrDescription)))
        return {};
    Value value;
    if (!discard && !put && failed(self, fromVariant(result, value), name))
        return {};
    return value;
}
double number(const Value &v) {
    double n = 0;
    return v.numeric(n) ? n : 0;
}
double dateValue(const Value &v) {
    double n = 0;
    return v.date(n) ? n : earliest;
}
i32 truth(const Value &v) {
    bool b = false;
    return v.logical(b) && b;
}

bool guidFromBytes(Object *data, GUID &id) {
    const auto value = bytes(data);
    if (value.size() != sizeof(GUID))
        return false;
    std::memcpy(&id, value.constData(), sizeof(GUID));
    return true;
}
// Integer inputs are lookup keys, never arbitrary vtables. A pointer from
// another apartment or one whose last reference was released is invalid.
IUnknown *heldInterface(i64 handle) {
    if (!handle || !currentApartment)
        return nullptr;
    if (sizeof(void *) == 4 && (handle < INT32_MIN || handle > UINT32_MAX))
        return nullptr;
    auto it = currentApartment->interfaces.constFind(quintptr(handle));
    return it == currentApartment->interfaces.cend() || it->empty() ? nullptr : it->back().Get();
}
i64 holdInterface(ComPtr<IUnknown> value) {
    if (!value || !currentApartment)
        return 0;
    auto key = quintptr(value.Get());
    currentApartment->interfaces[key].push_back(std::move(value));
    return i64(key);
}
template <typename T> HRESULT heldAs(i64 handle, ComPtr<T> &out) {
    auto source = heldInterface(handle);
    return source ? source->QueryInterface(IID_PPV_ARGS(&out)) : E_POINTER;
}
struct SystemString {
    BSTR value;
    explicit SystemString(const QString &s) : value(asBstr(s)) {}
    ~SystemString() { SysFreeString(value); }
    Q_DISABLE_COPY(SystemString)
};
HRESULT dispatchInterface(Automation *self, REFIID iid, void **out) {
    if (!self->ref)
        return E_POINTER;
    ComPtr<IUnknown> disp;
    const auto hr = resolveNative(self->ref, disp);
    return FAILED(hr) ? hr : disp->QueryInterface(iid, out);
}
} // namespace
i32 initializeThread() {
    return initialize();
}
} // namespace e::rt::automation

using namespace e::rt;
using namespace e::rt::automation;
using Microsoft::WRL::ComPtr;

extern "C" {
i32 e_interface_create(Object *clsid, Object *iid, i64 *out) {
    *out = 0;
    CLSID cls;
    IID id;
    if (!guidFromBytes(clsid, cls) || !guidFromBytes(iid, id))
        return E_INVALIDARG;
    auto hr = initialize();
    ComPtr<IUnknown> created;
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(cls, nullptr, CLSCTX_INPROC_SERVER, id,
                              reinterpret_cast<void **>(created.GetAddressOf()));
    if (SUCCEEDED(hr))
        *out = holdInterface(std::move(created));
    return hr;
}
i32 e_interface_query(i64 handle, Object *iid, i64 *out) {
    *out = 0;
    auto source = heldInterface(handle);
    if (!source)
        return E_POINTER;
    IID id;
    if (!guidFromBytes(iid, id))
        return E_INVALIDARG;
    ComPtr<IUnknown> result;
    auto hr = source->QueryInterface(id, reinterpret_cast<void **>(result.GetAddressOf()));
    if (SUCCEEDED(hr))
        *out = holdInterface(std::move(result));
    return hr;
}
i32 e_interface_add_ref(i64 handle) {
    auto source = heldInterface(handle);
    if (!source)
        return 0;
    auto count = source->AddRef();
    ComPtr<IUnknown> ref;
    ref.Attach(source);
    holdInterface(std::move(ref));
    return i32(count);
}
i32 e_interface_release(i64 handle) {
    if (!heldInterface(handle))
        return 0;
    auto &entries = currentApartment->interfaces;
    auto it = entries.find(quintptr(handle));
    auto source = it->back().Detach();
    it->pop_back();
    if (it->empty())
        entries.erase(it);
    return i32(source->Release());
}
i64 e_interface_hold(Automation *object) {
    ComPtr<IUnknown> value;
    if (!object || FAILED(resolveNative(object->ref, value)))
        return 0;
    return holdInterface(std::move(value));
}
i32 e_accessible_location(Automation *object, i32 child, i32 *left, i32 *top, i32 *width, i32 *height) {
    // accLocation has four LONG outputs. Passing ordinary IDispatch
    // argument values loses all four writes, even on a successful call.
    *left = *top = *width = *height = 0;
    if (!object || child < 0)
        return false;
    ComPtr<IAccessible> accessible;
    auto hr = dispatchInterface(object, IID_PPV_ARGS(&accessible));
    if (FAILED(hr))
        return false;
    VARIANT id{};
    id.vt = VT_I4;
    id.lVal = child;
    LONG x = 0, y = 0, w = 0, h = 0;
    if (accessible->accLocation(&x, &y, &w, &h, id) != S_OK || w < 0 || h < 0)
        return false;
    *left = x;
    *top = y;
    *width = w;
    *height = h;
    return true;
}
i32 e_interface_next(i64 handle, i32 count, Array *items, i32 *fetched) {
    *fetched = 0;
    if (!items || count < 1 || size_t(count) > items->data.size())
        return E_INVALIDARG;
    ComPtr<IEnumVARIANT> enumerator;
    auto hr = heldAs(handle, enumerator);
    if (FAILED(hr))
        return hr;
    Arguments values(count);
    ULONG n = 0;
    hr = enumerator->Next(ULONG(count), values.values.data(), &n);
    if (FAILED(hr))
        return hr;
    if (n > ULONG(count))
        return E_UNEXPECTED;
    for (ULONG i = 0; i < n; ++i) {
        auto target = dynamic_cast<Variant *>(items->data[i].object);
        if (!target)
            return E_INVALIDARG;
        Value value;
        auto status = fromVariant(values.values[i], value);
        if (FAILED(status))
            return status;
        target->value = std::move(value);
    }
    *fetched = i32(n);
    return hr;
}
i32 e_local_wmi_connect(i64 handle, Object *name, i64 *out) {
    *out = 0;
    const auto scope = str(name).trimmed();
    // No server names, credentials or remote namespaces.
    static const QRegularExpression local(R"(^root(?:\\[a-zA-Z_0-9]+)+$)",
                                          QRegularExpression::CaseInsensitiveOption);
    if (!local.match(scope).hasMatch())
        return E_INVALIDARG;
    ComPtr<IWbemLocator> locator;
    auto hr = heldAs(handle, locator);
    if (FAILED(hr))
        return hr;
    SystemString path(scope);
    if (!path.value)
        return E_OUTOFMEMORY;
    ComPtr<IWbemServices> service;
    hr = locator->ConnectServer(path.value, nullptr, nullptr, nullptr, 0, nullptr, nullptr, &service);
    if (SUCCEEDED(hr))
        hr = CoSetProxyBlanket(service.Get(), RPC_C_AUTHN_WINNT, RPC_C_AUTHZ_NONE, nullptr,
                               RPC_C_AUTHN_LEVEL_CALL, RPC_C_IMP_LEVEL_IMPERSONATE, nullptr, EOAC_NONE);
    if (SUCCEEDED(hr))
        *out = holdInterface(std::move(service));
    return hr;
}
i32 e_local_wmi_select(i64 handle, Object *statement, i32 flags, i64 *out) {
    *out = 0;
    const auto query = str(statement).trimmed();
    if (query.contains(QChar::Null) || !query.startsWith("SELECT ", Qt::CaseInsensitive))
        return E_INVALIDARG;
    ComPtr<IWbemServices> service;
    auto hr = heldAs(handle, service);
    if (FAILED(hr))
        return hr;
    SystemString wql(QStringLiteral("WQL")), sql(query);
    if (!wql.value || !sql.value)
        return E_OUTOFMEMORY;
    ComPtr<IEnumWbemClassObject> rows;
    hr = service->ExecQuery(wql.value, sql.value, flags, nullptr, &rows);
    if (SUCCEEDED(hr))
        *out = holdInterface(std::move(rows));
    return hr;
}
i32 e_local_wmi_next(i64 handle, i32 timeout, i64 *out, i32 *fetched) {
    *out = 0;
    *fetched = 0;
    ComPtr<IEnumWbemClassObject> rows;
    auto hr = heldAs(handle, rows);
    if (FAILED(hr))
        return hr;
    ComPtr<IWbemClassObject> row;
    ULONG count = 0;
    hr = rows->Next(timeout, 1, row.GetAddressOf(), &count);
    if (SUCCEEDED(hr) && count && row) {
        *out = holdInterface(std::move(row));
        *fetched = 1;
    }
    return hr;
}
i32 e_local_wmi_get(i64 handle, Object *name, Variant **out) {
    if (!out || !*out)
        return E_POINTER;
    const auto property = str(name).toStdWString();
    ComPtr<IWbemClassObject> row;
    auto hr = heldAs(handle, row);
    if (FAILED(hr))
        return hr;
    ScopedVariant result;
    hr = row->Get(property.c_str(), 0, &result, nullptr, nullptr);
    Value value;
    if (SUCCEEDED(hr))
        hr = fromVariant(result, value);
    if (SUCCEEDED(hr))
        (*out)->value = std::move(value);
    return hr;
}
Object *e_variant_argument(Object *source, i32 array) {
    auto items = array ? dynamic_cast<Array *>(source) : nullptr;
    if (!source || (array && (!items || !items->managed)))
        error("外部命令需要变体型变量或数组");
    if (FAILED(initialize()))
        error("无法初始化变体型的 COM 环境");
    auto arg = std::make_unique<ForeignVariants>(source, items);
    auto &values = arg->args.values;
    for (size_t i = 0; i < values.size(); ++i)
        if (FAILED(toVariant(arg->item(i)->value, values[i])))
            error("变体型参数无法转换为 VARIANT");
    return arg.release();
}
void *e_variant_pointer(ForeignVariants *arg) {
    auto &values = arg->args.values;
    return values.empty() ? nullptr : values.data();
}
void e_variant_result(ForeignVariants *arg) {
    auto &values = arg->args.values;
    if (arg->array && arg->array->data.size() != values.size())
        error("外部命令调用期间变体型数组大小发生变化");
    for (size_t i = 0; i < values.size(); ++i) {
        Value value;
        if (FAILED(fromVariant(values[i], value)))
            error("不能读取外部命令返回的 VARIANT");
        arg->item(i)->value = std::move(value);
    }
}
Object *e_com_new() {
    return new Automation;
}
// The bridge owns exactly one COM reference for the call. An [out]
// parameter starts null even when the Easy Language variable is nonempty.
Object *e_com_argument(Automation *self, i32 output) {
    if (!self)
        error("外部命令需要有效的 COM 对象变量");
    auto arg = std::make_unique<ForeignInterface>();
    auto hr = output ? initialize() : resolveNative(self->ref, arg->value);
    if (failed(self, hr))
        error("外部命令无法取得 COM 接口 " + self->lastError);
    return arg.release();
}
void *e_com_pointer(ForeignInterface *arg, i32 output) {
    if (output)
        return arg->value.GetAddressOf();
    return arg->value.Get();
}
void e_com_result(Automation *self, ForeignInterface *arg) {
    failed(self, DispatchRef::keep(arg->value.Get(), self->ref, true), "COM 输出参数");
}
void e_com_copy(Automation *self, Automation *src) {
    self->ref = src->ref;
    self->lastError.clear();
}
i32 e_com_create(Automation *self, Object *name, Object *library) {
    return activate(self, str(name), str(library), false);
}
i32 e_com_active(Automation *self, Object *name) {
    return activate(self, str(name), {}, true);
}
void e_com_clear(Automation *self) {
    self->ref.clear();
    self->lastError.clear();
}
i32 e_com_empty(Automation *self) {
    return self->ref.isNull();
}
i32 e_com_equal(Automation *self, Automation *other) {
    if (self->ref == other->ref)
        return true;
    if (!self->ref || !other->ref)
        return false;
    ComPtr<IUnknown> a, b;
    return SUCCEEDED(dispatchInterface(self, IID_PPV_ARGS(&a))) &&
           SUCCEEDED(dispatchInterface(other, IID_PPV_ARGS(&b))) && a.Get() == b.Get();
}
Object *e_com_error(Automation *self) {
    return text(self->lastError);
}
i32 e_com_query(Automation *self, const void *slot, i32 type, Object *guid) {
    Value v;
    if (!read(slot, type, v) || !v.dispatch) {
        failed(self, E_NOINTERFACE);
        return false;
    }
    IID id = IID_IDispatch;
    auto s = str(guid).trimmed();
    if (!s.isEmpty() && failed(self, IIDFromString(reinterpret_cast<LPCOLESTR>(s.utf16()), &id)))
        return false;
    ComPtr<IDispatch> disp;
    ComPtr<IUnknown> object;
    if (failed(self, resolve(v.dispatch, disp)) ||
        failed(self, disp->QueryInterface(id, reinterpret_cast<void **>(object.GetAddressOf()))))
        return false;
    return !failed(self, DispatchRef::keep(object.Get(), self->ref));
}

#define COM_ARGS Automation *self, Object *name, i32 count, const void *const *args, const i32 *tags
#define COM_GET invoke(self, name, DISPATCH_PROPERTYGET, count, args, tags)
#define COM_CALL invoke(self, name, DISPATCH_METHOD, count, args, tags)
Object *e_com_get_text(COM_ARGS) {
    return text(COM_GET.string());
}
double e_com_get_number(COM_ARGS) {
    return number(COM_GET);
}
i32 e_com_get_bool(COM_ARGS) {
    return truth(COM_GET);
}
double e_com_get_date(COM_ARGS) {
    return dateValue(COM_GET);
}
Object *e_com_get_object(COM_ARGS) {
    return new Automation(COM_GET.dispatch);
}
Object *e_com_get(COM_ARGS) {
    return new Variant(COM_GET);
}
i32 e_com_put(COM_ARGS) {
    invoke(self, name, DISPATCH_PROPERTYPUT, count, args, tags);
    return self->lastError.isEmpty();
}
void e_com_call(COM_ARGS) {
    invoke(self, name, DISPATCH_METHOD, count, args, tags, true);
}
Object *e_com_invoke(COM_ARGS) {
    return new Variant(COM_CALL);
}
Object *e_com_text(COM_ARGS) {
    return text(COM_CALL.string());
}
double e_com_number(COM_ARGS) {
    return number(COM_CALL);
}
i32 e_com_bool(COM_ARGS) {
    return truth(COM_CALL);
}
double e_com_date(COM_ARGS) {
    return dateValue(COM_CALL);
}
Object *e_com_dispatch(COM_ARGS) {
    return new Automation(COM_CALL.dispatch);
}
#undef COM_CALL
#undef COM_GET
#undef COM_ARGS

i32 e_com_picture(Automation *self, Object *data) {
    ComPtr<IPicture> picture;
    auto hr = initialize();
    if (SUCCEEDED(hr))
        hr = loadPicture(bytes(data), picture);
    if (SUCCEEDED(hr))
        hr = DispatchRef::keep(picture.Get(), self->ref);
    return !failed(self, hr, "创建图片对象");
}
Object *e_com_get_picture(Automation *self) {
    ComPtr<IPicture> picture;
    auto hr = dispatchInterface(self, IID_PPV_ARGS(&picture));
    QByteArray image;
    if (SUCCEEDED(hr))
        hr = savePicture(picture.Get(), image);
    return new Text(failed(self, hr, "取回图片") ? QByteArray() : image);
}
i32 e_com_font(Automation *self, Record *font) {
    auto &f = font->fields;
    auto name = str(f[6].object).toStdWString();
    FONTDESC spec{};
    spec.cbSizeofstruct = sizeof(spec);
    spec.lpstrName = name.data();
    spec.cySize.int64 = qint64(qBound(1, int(f[5].value), 768)) * 10000;
    spec.sWeight = f[1].value ? FW_BOLD : FW_NORMAL;
    spec.sCharset = DEFAULT_CHARSET;
    spec.fItalic = bool(f[2].value);
    spec.fStrikethrough = bool(f[3].value);
    spec.fUnderline = bool(f[4].value);
    ComPtr<IFont> object;
    auto hr = initialize();
    if (SUCCEEDED(hr))
        hr = OleCreateFontIndirect(&spec, IID_PPV_ARGS(&object));
    if (SUCCEEDED(hr))
        hr = DispatchRef::keep(object.Get(), self->ref);
    return !failed(self, hr);
}
Object *e_com_get_font(Automation *self) {
    static const char kinds[7] = {0, 0, 0, 0, 0, 0, 1};
    auto record = new Record(7, kinds, nullptr, 0, nullptr);
    ComPtr<IFont> font;
    auto hr = dispatchInterface(self, IID_PPV_ARGS(&font));
    BSTR name = nullptr;
    CY size{};
    BOOL bold = 0, italic = 0, strike = 0, underline = 0;
    if (SUCCEEDED(hr))
        hr = font->get_Name(&name);
    if (SUCCEEDED(hr))
        hr = font->get_Size(&size);
    if (SUCCEEDED(hr))
        hr = font->get_Bold(&bold);
    if (SUCCEEDED(hr))
        hr = font->get_Italic(&italic);
    if (SUCCEEDED(hr))
        hr = font->get_Strikethrough(&strike);
    if (SUCCEEDED(hr))
        hr = font->get_Underline(&underline);
    if (!failed(self, hr)) {
        auto &f = record->fields;
        f[1].value = bool(bold);
        f[2].value = bool(italic);
        f[3].value = bool(strike);
        f[4].value = bool(underline);
        f[5].value = qRound(size.int64 / 10000.);
        f[6].object = text(asString(name));
    }
    SysFreeString(name);
    return record;
}
void e_com_view(Automation *self) {
    ComPtr<IDispatch> disp;
    ComPtr<ITypeInfo> info;
    if (failed(self, resolve(self->ref, disp)) ||
        failed(self, disp->GetTypeInfo(0, LOCALE_USER_DEFAULT, &info)))
        return;
    TYPEATTR *attr = nullptr;
    if (failed(self, info->GetTypeAttr(&attr)))
        return;
    QStringList lines;
    for (UINT i = 0; i < attr->cFuncs; ++i) {
        FUNCDESC *func = nullptr;
        if (FAILED(info->GetFuncDesc(i, &func)))
            continue;
        BSTR name = nullptr;
        if (SUCCEEDED(info->GetDocumentation(func->memid, &name, nullptr, nullptr, nullptr))) {
            lines << asString(name);
            SysFreeString(name);
        }
        info->ReleaseFuncDesc(func);
    }
    info->ReleaseTypeAttr(attr);
    lines.removeDuplicates();
    auto members = lines.join('\n');
    if (qobject_cast<QApplication *>(QCoreApplication::instance()) &&
        qApp->thread() == QThread::currentThread())
        QMessageBox::information(nullptr, "COM 对象成员", members);
    else
        std::fprintf(stderr, "%s\n", members.toUtf8().constData());
}
}
