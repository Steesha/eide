#include "cli/driver.hpp"
#include "platform/arguments.hpp"
#ifdef ECC_ENABLE_MCP
#include "mcp_server.hpp"
#endif
#include <cstdio>

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTextStream out(stdout), err(stderr);
    out.setCodec("UTF-8");
    err.setCodec("UTF-8");
#ifdef ECC_ENABLE_MCP
    e::cli::Driver driver(out, err, e::mcp::serve);
#else
    e::cli::Driver driver(out, err);
#endif
    return driver.run(e::applicationArguments().mid(1));
}
