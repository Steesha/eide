#include "../rt_record.hpp"
#ifdef Q_OS_WIN
#include "../libs/automation.hpp"
#include "../libs/extensions.hpp"
#include <qt_windows.h>
#include <commctrl.h>
#include <shobjidl.h>
#include <wrl/client.h>
#include <array>
#include <cstring>
#include <memory>

using namespace e::rt;
using Microsoft::WRL::ComPtr;
extern "C" i64 e_image_group_load_native(Object *data);
namespace {
HWND window(i64 value) {
    if (value > 0 && value <= INT32_MAX)
        if (auto widget = projectWidget(i32(value)))
            return reinterpret_cast<HWND>(widget->winId());
    return reinterpret_cast<HWND>(quintptr(value));
}
using WindowEvent = void (*)(i32);
using ButtonEvent = void (*)(i32, i32);
struct Handlers {
    i32 handle = 0;
    WindowEvent created = nullptr, destroyed = nullptr;
    ButtonEvent clicked = nullptr;
    std::shared_ptr<void> images;
};
// Only observe this application's Qt dispatcher. No replacement of the
// window procedure, numeric function addresses, or system message filters.
struct TaskbarEvents final : QAbstractNativeEventFilter {
    UINT created = RegisterWindowMessageW(L"TaskbarButtonCreated");
    QHash<HWND, Handlers> windows;
    TaskbarEvents() { QCoreApplication::instance()->installNativeEventFilter(this); }
    bool nativeEventFilter(const QByteArray &, void *message, long *) override {
        auto msg = static_cast<const MSG *>(message);
        if (!msg || !windows.contains(msg->hwnd))
            return false;
        // A callback can close the window, clear its registrations or
        // release the last reference to this taskbar object.
        const auto events = windows.value(msg->hwnd);
        if (msg->message == WM_DESTROY) {
            windows.remove(msg->hwnd);
            if (events.destroyed)
                events.destroyed(events.handle);
        } else if (created && msg->message == created && events.created) {
            events.created(events.handle);
        } else if (msg->message == WM_COMMAND && HIWORD(msg->wParam) == THBN_CLICKED && events.clicked) {
            events.clicked(events.handle, LOWORD(msg->wParam));
        }
        return false;
    }
};
// The shell object is apartment-bound. Each language copy owns one COM
// reference, plus any references explicitly acquired by that copy.
struct Taskbar final : NativeObject {
    ComPtr<ITaskbarList3> value;
    std::unique_ptr<TaskbarEvents> events;
    DWORD thread = 0;
    unsigned extra = 0;
    HRESULT status() const {
        if (!value)
            return E_POINTER;
        return thread == GetCurrentThreadId() ? S_OK : RPC_E_WRONG_THREAD;
    }
    void clear() {
        events.reset();
        while (extra) {
            value->Release();
            --extra;
        }
        value.Reset();
    }
    ~Taskbar() override { clear(); }
    Taskbar *clone() const override {
        if (value && FAILED(status()))
            error("任务栏对象只能在创建它的线程上复制");
        auto result = new Taskbar;
        result->value = value;
        result->thread = thread;
        return result;
    }
    bool same(const NativeObject *other) const override {
        auto bar = dynamic_cast<const Taskbar *>(other);
        return bar && bar->value.Get() == value.Get();
    }
    template <typename Method, typename... Args> i32 call(Method method, Args... args) {
        auto hr = status();
        return FAILED(hr) ? hr : (value.Get()->*method)(args...);
    }
    Handlers *handlers(i64 id) {
        auto app = QCoreApplication::instance();
        if (!app || app->thread() != QThread::currentThread())
            return nullptr;
        auto hwnd = window(id);
        DWORD pid = 0;
        if (!hwnd || GetWindowThreadProcessId(hwnd, &pid) != GetCurrentThreadId() ||
            pid != GetCurrentProcessId())
            return nullptr;
        if (!events)
            events = std::make_unique<TaskbarEvents>();
        auto &target = events->windows[hwnd];
        target.handle = i32(id);
        return &target;
    }
    template <typename Callback> i32 watch(i64 id, Callback Handlers::*field, Callback callback) {
        if (!callback)
            return false;
        auto target = handlers(id);
        if (!target)
            return false;
        target->*field = callback;
        return true;
    }
};
bool matches(Object *input, REFGUID id) {
    auto data = bytes(input);
    return data.size() == sizeof(GUID) && !std::memcmp(data.constData(), &id, sizeof(GUID));
}
i32 buttons(Taskbar *self, i64 handle, Array *items, bool add) {
    std::array<THUMBBUTTON, 7> native{};
    if (!items || items->data.empty() || items->data.size() > native.size())
        return E_INVALIDARG;
    for (size_t i = 0; i < items->data.size(); ++i) {
        auto record = dynamic_cast<Record *>(items->data[i].object);
        if (!record || record->fields.size() != 6 || !record->kinds[4])
            return E_INVALIDARG;
        const auto &fields = record->fields;
        auto &out = native[i];
        out.dwMask = THUMBBUTTONMASK(fields[0].value);
        out.iId = UINT(fields[1].value);
        out.iBitmap = UINT(fields[2].value);
        out.hIcon = reinterpret_cast<HICON>(quintptr(fields[3].value));
        auto tip = str(fields[4].object).left(int(std::size(out.szTip)) - 1);
        if (!tip.isEmpty() && tip.at(tip.size() - 1).isHighSurrogate())
            tip.chop(1);
        tip.toWCharArray(out.szTip);
        out.dwFlags = THUMBBUTTONFLAGS(fields[5].value);
    }
    return self->call(add ? &ITaskbarList3::ThumbBarAddButtons : &ITaskbarList3::ThumbBarUpdateButtons,
                      window(handle), UINT(items->data.size()), native.data());
}
} // namespace

extern "C" {
Object *e_taskbar_new() {
    return new Taskbar;
}
i32 e_taskbar_on_created(Taskbar *self, i64 handle, WindowEvent event) {
    return self->watch(handle, &Handlers::created, event);
}
i32 e_taskbar_on_click(Taskbar *self, i64 handle, ButtonEvent event) {
    return self->watch(handle, &Handlers::clicked, event);
}
i32 e_taskbar_on_destroy(Taskbar *self, i64 handle, WindowEvent event) {
    return self->watch(handle, &Handlers::destroyed, event);
}
i32 e_taskbar_create(Taskbar *self, Object *clsid, Object *iid) {
    if (clsid && !matches(clsid, CLSID_TaskbarList))
        return CLASS_E_CLASSNOTAVAILABLE;
    if (iid && !matches(iid, __uuidof(ITaskbarList3)))
        return E_NOINTERFACE;
    HRESULT hr = automation::initializeThread();
    ComPtr<ITaskbarList3> value;
    if (SUCCEEDED(hr))
        hr = CoCreateInstance(CLSID_TaskbarList, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&value));
    if (SUCCEEDED(hr))
        hr = value->HrInit();
    if (SUCCEEDED(hr)) {
        self->clear();
        self->value = std::move(value);
        self->thread = GetCurrentThreadId();
    }
    return hr;
}
void e_taskbar_clear(Taskbar *self) {
    self->clear();
}
i64 e_taskbar_address(Taskbar *self) {
    return SUCCEEDED(self->status()) ? i64(quintptr(self->value.Get())) : 0;
}
i32 e_taskbar_query(Taskbar *self, Object *iid, Taskbar **dest) {
    auto hr = self->status();
    if (FAILED(hr))
        return hr;
    if (!dest || !*dest)
        return E_POINTER;
    if (!matches(iid, __uuidof(ITaskbarList3)))
        return E_NOINTERFACE;
    ComPtr<ITaskbarList3> value;
    hr = self->value.As(&value);
    if (SUCCEEDED(hr)) {
        (*dest)->clear();
        (*dest)->value = std::move(value);
        (*dest)->thread = GetCurrentThreadId();
    }
    return hr;
}
i32 e_taskbar_add_ref(Taskbar *self) {
    if (FAILED(self->status()))
        return 0;
    ++self->extra;
    return i32(self->value->AddRef());
}
i32 e_taskbar_release(Taskbar *self) {
    if (FAILED(self->status()))
        return 0;
    if (!self->extra) {
        self->events.reset();
        return i32(self->value.Detach()->Release());
    }
    --self->extra;
    return i32(self->value->Release());
}
i32 e_taskbar_initialize(Taskbar *self) {
    return self->call(&ITaskbarList3::HrInit);
}
i32 e_taskbar_add_tab(Taskbar *self, i64 hwnd) {
    return self->call(&ITaskbarList3::AddTab, window(hwnd));
}
i32 e_taskbar_delete_tab(Taskbar *self, i64 hwnd) {
    return self->call(&ITaskbarList3::DeleteTab, window(hwnd));
}
i32 e_taskbar_activate_tab(Taskbar *self, i64 hwnd) {
    return self->call(&ITaskbarList3::ActivateTab, window(hwnd));
}
i32 e_taskbar_active_alt(Taskbar *self, i64 hwnd) {
    return self->call(&ITaskbarList3::SetActiveAlt, window(hwnd));
}
i32 e_taskbar_fullscreen(Taskbar *self, i64 hwnd, i32 active) {
    return self->call(&ITaskbarList3::MarkFullscreenWindow, window(hwnd), BOOL(active));
}
i32 e_taskbar_progress(Taskbar *self, i64 hwnd, i64 completed, i64 total) {
    if (completed < 0 || total <= 0)
        return E_INVALIDARG;
    return self->call(&ITaskbarList3::SetProgressValue, window(hwnd), ULONGLONG(completed),
                      ULONGLONG(total));
}
i32 e_taskbar_progress_state(Taskbar *self, i64 hwnd, i32 state) {
    return self->call(&ITaskbarList3::SetProgressState, window(hwnd), TBPFLAG(state));
}
i32 e_taskbar_register_tab(Taskbar *self, i64 tab, i64 parent) {
    return self->call(&ITaskbarList3::RegisterTab, window(tab), window(parent));
}
i32 e_taskbar_unregister_tab(Taskbar *self, i64 tab) {
    return self->call(&ITaskbarList3::UnregisterTab, window(tab));
}
i32 e_taskbar_order(Taskbar *self, i64 tab, i64 before) {
    return self->call(&ITaskbarList3::SetTabOrder, window(tab), window(before));
}
i32 e_taskbar_active(Taskbar *self, i64 tab, i64 parent, i32 reserved) {
    return self->call(&ITaskbarList3::SetTabActive, window(tab), window(parent), DWORD(reserved));
}
i32 e_taskbar_add_buttons(Taskbar *self, i64 hwnd, Array *items) {
    return buttons(self, hwnd, items, true);
}
i32 e_taskbar_update_buttons(Taskbar *self, i64 hwnd, Array *items) {
    return buttons(self, hwnd, items, false);
}
i32 e_taskbar_images(Taskbar *self, i64 hwnd, Object *data) {
    const auto status = self->status();
    if (FAILED(status))
        return status;
    auto handle = window(hwnd);
    if (!self->handlers(hwnd))
        return E_INVALIDARG;
    auto list = reinterpret_cast<HIMAGELIST>(quintptr(e_image_group_load_native(data)));
    if (!list)
        return E_INVALIDARG;
    std::shared_ptr<void> images(list, [](void *p) { ImageList_Destroy(static_cast<HIMAGELIST>(p)); });
    auto hr = self->value->ThumbBarSetImageList(handle, list);
    // COM may pump messages, including WM_DESTROY. Recheck the window
    // registration after the call, and keep the old list on failure.
    if (SUCCEEDED(hr) && self->events) {
        auto it = self->events->windows.find(handle);
        if (it != self->events->windows.end())
            it->images = std::move(images);
    }
    return hr;
}
i32 e_taskbar_overlay(Taskbar *self, i64 hwnd, i64 icon, Object *description) {
    auto s = str(description).toStdWString();
    return self->call(&ITaskbarList3::SetOverlayIcon, window(hwnd), reinterpret_cast<HICON>(quintptr(icon)),
                      s.c_str());
}
i32 e_taskbar_tip(Taskbar *self, i64 hwnd, Object *tip) {
    auto s = str(tip).toStdWString();
    return self->call(&ITaskbarList3::SetThumbnailTooltip, window(hwnd), s.c_str());
}
i32 e_taskbar_clip(Taskbar *self, i64 hwnd, i32 left, i32 top, i32 right, i32 bottom) {
    RECT rect{left, top, right, bottom};
    return self->call(&ITaskbarList3::SetThumbnailClip, window(hwnd), &rect);
}
} // extern "C"
#endif
