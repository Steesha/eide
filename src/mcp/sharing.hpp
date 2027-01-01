#pragma once
#include "mcp_common.hpp"
#include <QProcess>
#include <functional>

namespace e::ide {
struct Sharing {
    Str name = "default";
    bool writable = false;
    std::optional<mcp::HttpEndpoint> http;
    bool remember = false;
    static std::optional<Sharing> load(const Str &project);
    void save(const Str &project) const;
};

// Owned by one project bridge. Closing the control pipe also stops a child
// when its parent window disappears without running a normal shutdown.
class HttpChild {
    QProcess process;

public:
    void start(const mcp::HttpEndpoint &endpoint, const Str &ipcName, QObject *owner,
               const std::function<void()> &onExit);
    ~HttpChild();
};
} // namespace e::ide
