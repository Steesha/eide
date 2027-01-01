#pragma once

#include "mcp/protocol.hpp"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace e::mcp {
// Project snapshots and compilation share mutable state. Only the worker
// touches this state. The transport can still handle pings and cancellations.
class CallQueue {
    struct Call {
        Reply reply;
        Str name;
        Json args;
        bool cancelled = false;
    };
    Tools tools;
    std::mutex lock;
    std::condition_variable available;
    std::deque<Call> work;
    bool stopping = false;
    std::thread worker;
    void process();
    Json execute(const Call &task);

public:
    explicit CallQueue(Config config);
    ~CallQueue();
    const List &definitions() const { return tools.definitions; }
    void enqueue(const Reply &reply, const Json &params);
    void cancel(const QJsonValue &id);
};
} // namespace e::mcp
