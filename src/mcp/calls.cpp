#include "mcp/calls.hpp"
#include <algorithm>

namespace e::mcp {
CallQueue::CallQueue(Config config) : tools(std::move(config)), worker([this] { process(); }) {
}
CallQueue::~CallQueue() {
    {
        std::lock_guard<std::mutex> guard(lock);
        stopping = true;
    }
    available.notify_one();
    worker.join();
}

Json CallQueue::execute(const Call &task) {
    Json result;
    try {
        result = tools.call(task.name, task.args);
    } catch (const std::exception &error) {
        result = {{"ok", false}, {"error", Str::fromUtf8(error.what())}};
    }
    Json response{{"content", List{Json{{"type", "text"}, {"text", Str::fromUtf8(compact(result))}}}},
                  {"isError", !result.value("ok").toBool(true)}};
    if (task.reply.protocol >= "2025-06-18")
        response["structuredContent"] = result;
    return response;
}

void CallQueue::process() {
    std::unique_lock<std::mutex> guard(lock);
    for (;;) {
        available.wait(guard, [&] { return stopping || !work.empty(); });
        if (work.empty())
            return;
        if (work.front().cancelled || (stopping && tools.config.http)) {
            work.pop_front();
            continue;
        }
        const auto task = work.front();
        guard.unlock();
        auto result = execute(task);
        guard.lock();
        const bool cancelled = work.front().cancelled;
        work.pop_front();
        guard.unlock();
        if (!cancelled)
            task.reply.success(std::move(result));
        guard.lock();
    }
}

void CallQueue::enqueue(const Reply &reply, const Json &params) {
    const auto name = params["name"].toString();
    const auto arguments = params.value("arguments");
    if (name.isEmpty() || (!arguments.isUndefined() && !arguments.isObject()))
        return reply.error(-32602, "工具调用需要 name 和对象类型的 arguments");
    const auto &catalog = definitions();
    if (std::none_of(catalog.begin(), catalog.end(),
                     [&](const auto &tool) { return tool.toObject()["name"] == name; }))
        return reply.error(-32602, "未启用或不存在的工具 " + name);
    std::lock_guard<std::mutex> guard(lock);
    if (work.size() >= 32)
        return reply.error(-32000, "请求过多，请稍后重试");
    if (!tools.config.http)
        for (const auto &task : work)
            if (task.reply.id == reply.id)
                return reply.error(-32600, "重复的请求编号");
    work.push_back({reply, name, arguments.toObject()});
    available.notify_one();
}

void CallQueue::cancel(const QJsonValue &id) {
    std::lock_guard<std::mutex> guard(lock);
    for (auto &task : work)
        if (task.reply.id == id)
            task.cancelled = true;
}
} // namespace e::mcp
