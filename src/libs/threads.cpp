#include "../rt.hpp"
#ifdef Q_OS_WIN
#include "../rt_array.hpp"
#include "variant.hpp"
#include <qt_windows.h>
#include <process.h>
#endif
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

using namespace e::rt;
namespace {
using Entry = void (*)(i32);
struct Job {
    std::atomic<bool> stopping{false};
    bool done = false, exposed = false;
};
thread_local Job *current = nullptr;
bool stopping() {
    return current && current->stopping.load(std::memory_order_acquire);
}

struct Permit {
    std::thread::id owner;
    size_t depth = 0, waiters = 0;
};

// A handle is never a native thread ID or address. The registry keeps
// unexposed and explicitly closed jobs alive until their callbacks return.
struct Registry {
    std::mutex mutex;
    std::condition_variable changed;
    std::map<i32, std::shared_ptr<Job>> jobs;
    std::map<i32, Permit> permits;
    i32 next = 0;
    size_t active = 0;
    bool shuttingDown = false;

    i32 allocate() {
        do {
            if (next == std::numeric_limits<i32>::max())
                next = 0;
            ++next;
        } while (jobs.count(next) || permits.count(next));
        return next;
    }
    std::shared_ptr<Job> lookup(i32 id) const {
        auto it = jobs.find(id);
        return it != jobs.end() && it->second->exposed ? it->second : nullptr;
    }
};
Registry &registry() {
    static Registry instance;
    return instance;
}

// This guard covers a normal return, an early return at a cancellation
// checkpoint, and nested permits abandoned by a callback. At-thread-exit
// notification also allows thread-local destructors to finish before the
// main program releases its globals.
struct Running {
    i32 id;
    bool native;
    Running(i32 id, Job *job, bool native = false) : id(id), native(native) { current = job; }
    ~Running() {
        auto &r = registry();
        std::unique_lock lock(r.mutex);
        for (auto &entry : r.permits) {
            auto &p = entry.second;
            if (p.owner != std::this_thread::get_id())
                continue;
            p.owner = {};
            p.depth = 0;
        }
        current->done = true;
        if (!current->exposed)
            r.jobs.erase(id);
        --r.active;
        current = nullptr;
        if (native)
            r.changed.notify_all();
        else
            std::notify_all_at_thread_exit(r.changed, std::move(lock));
    }
};
#ifdef Q_OS_WIN
// Only LLVM-generated descriptors are accepted at this ABI boundary. The
// function always has the same signature. No user-provided address is run.
struct WorkerSignature {
    void (*invoke)(ComponentValue *const *);
    i32 count;
    i32 kinds[e::ir::maxWorkerArgs];
};
struct Worker {
    const WorkerSignature *signature;
    ComponentValue *values[e::ir::maxWorkerArgs] = {};
    std::shared_ptr<Job> job = std::make_shared<Job>();
    i32 id = 0;
    ~Worker() {
        for (auto value : values)
            release(value);
    }
    static unsigned __stdcall run(void *payload) {
        std::unique_ptr<Worker> work(static_cast<Worker *>(payload));
        // MSVC's std::thread exit callback does not run for _beginthreadex.
        // Register this before any callback TLS, so it is destroyed last and
        // the registry lock is released by the thread that acquired it.
        thread_local Running running(work->id, work->job.get(), true);
        if (!stopping())
            work->signature->invoke(work->values);
        return 0;
    }
};
#endif
} // namespace

extern "C" {
i32 e_thread_stopping() {
    return stopping();
}
#ifdef Q_OS_WIN
i32 e_thread_start_values(const WorkerSignature *signature, const Array *args, i32 width, i32 paused,
                          i32 *threadId) {
    *threadId = 0;
    if (!signature || !args || !args->managed || args->dims.size() != 1 || stopping() ||
        args->data.size() > e::ir::maxWorkerArgs || args->data.size() < size_t(signature->count) ||
        (width != 0 && width != 4 && width != 8))
        return 0;
    auto work = std::make_unique<Worker>();
    work->signature = signature;
    for (size_t i = 0; i < args->data.size(); ++i) {
        auto value = static_cast<ComponentValue *>(args->data[i].object);
        // A forwarded, omitted 通用型 is null. Only allow trailing omissions.
        if (i >= size_t(signature->count)) {
            if (value)
                return 0;
            continue;
        }
        if (!value || i32(value->kind()) != signature->kinds[i])
            return 0;
        const auto t = value->kind();
        if (width == 0   ? t != e::ir::Text && t != e::ir::Binary
            : width == 8 ? t != e::ir::Long && t != e::ir::Real && t != e::ir::Date
                         : t != e::ir::Byte && t != e::ir::Short && t != e::ir::Int && t != e::ir::Float &&
                               t != e::ir::Bool)
            return 0;
        // Immutable boxes own their text and byte buffers. Reassigning the
        // caller's variable or destroying its array cannot invalidate a job.
        retain(value);
        work->values[i] = value;
    }
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    if (r.shuttingDown)
        return 0;
    work->id = r.allocate();
    r.jobs.emplace(work->id, work->job);
    ++r.active;
    unsigned tid = 0;
    auto payload = work.release();
    auto handle = _beginthreadex(nullptr, 0, &Worker::run, payload, paused ? CREATE_SUSPENDED : 0, &tid);
    if (!handle) {
        work.reset(payload);
        r.jobs.erase(work->id);
        --r.active;
        return 0;
    }
    *threadId = i32(tid);
    return i32(handle);
}
#endif
i32 e_thread_start(Entry entry, i32 argument, i32 *handle) {
    if (handle)
        *handle = 0;
    if (!entry || stopping())
        return 0;
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    if (r.shuttingDown)
        return 0;
    auto id = r.allocate();
    auto job = std::make_shared<Job>();
    job->exposed = handle != nullptr;
    r.jobs.emplace(id, job);
    ++r.active;
    if (handle)
        *handle = id;
    try {
        std::thread([job, id, entry, argument] {
            Running running(id, job.get());
            if (!stopping())
                entry(argument);
        }).detach();
    } catch (const std::system_error &) {
        --r.active;
        r.jobs.erase(id);
        if (handle)
            *handle = 0;
        return 0;
    }
    return 1;
}
i32 e_thread_permit_new() {
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    if (r.shuttingDown || stopping())
        return 0;
    auto id = r.allocate();
    r.permits.emplace(id, Permit{});
    return id;
}
i32 e_thread_permit_delete(i32 id) {
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    auto it = r.permits.find(id);
    if (it == r.permits.end() || it->second.depth || it->second.waiters)
        return 0;
    r.permits.erase(it);
    return 1;
}
void e_thread_enter(i32 id) {
    auto &r = registry();
    std::unique_lock lock(r.mutex);
    auto it = r.permits.find(id);
    if (it == r.permits.end())
        return;
    auto &p = it->second;
    auto self = std::this_thread::get_id();
    ++p.waiters;
    r.changed.wait(lock, [&] { return !p.depth || p.owner == self || stopping(); });
    --p.waiters;
    if (stopping())
        return;
    p.owner = self;
    ++p.depth;
}
void e_thread_leave(i32 id) {
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    auto it = r.permits.find(id);
    if (it == r.permits.end() || it->second.owner != std::this_thread::get_id())
        return;
    if (!--it->second.depth) {
        it->second.owner = {};
        r.changed.notify_all();
    }
}
i32 e_thread_wait(i32 handle, i32 timeout) {
    auto &r = registry();
    std::unique_lock lock(r.mutex);
    auto job = r.lookup(handle);
    if (!job || job.get() == current)
        return 0;
    auto finished = [&] {
        return job->done || stopping();
    };
    if (timeout > 0)
        r.changed.wait_for(lock, std::chrono::milliseconds(timeout), finished);
    else
        r.changed.wait(lock, finished);
    return job->done;
}
i32 e_thread_stop(i32 handle) {
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    auto job = r.lookup(handle);
    if (!job || job->done || job->stopping.exchange(true))
        return 0;
    r.changed.notify_all();
    return 1;
}
i32 e_thread_close(i32 handle) {
    auto &r = registry();
    std::lock_guard lock(r.mutex);
    auto job = r.lookup(handle);
    if (!job)
        return 0;
    job->exposed = false;
    if (job->done)
        r.jobs.erase(handle);
    return 1;
}
void e_thread_delay(i32 millis) {
    if (millis <= 0)
        return;
    auto delay = std::chrono::milliseconds(millis);
    if (!current)
        return std::this_thread::sleep_for(delay);
    auto &r = registry();
    std::unique_lock lock(r.mutex);
    r.changed.wait_for(lock, delay, stopping);
}
void e_threads_shutdown(i32 exitCode) {
    auto &r = registry();
    std::unique_lock lock(r.mutex);
    r.shuttingDown = true;
    for (auto &entry : r.jobs)
        if (!entry.second->done)
            entry.second->stopping.store(true);
    r.changed.notify_all();
    // A callback may be blocked in a system call lacking a cancellation
    // point. Never destroy shared objects under an executing callback.
    if (!r.changed.wait_for(lock, std::chrono::seconds(2), [&] { return !r.active; }))
        endProgram(exitCode);
    r.jobs.clear();
    r.permits.clear();
}
} // extern "C"
