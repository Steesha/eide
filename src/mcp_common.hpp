#pragma once
#include "project.hpp"
#include <QRegularExpression>

namespace e::mcp {
// Local IDE IPC is private to ecc and the running workbench. No project or
// session data is stored in an additional file.
constexpr int requestLimit = 4 * 1024 * 1024;
constexpr int snapshotLimit = 128 * 1024 * 1024;
Bytes compact(const Json &object);
struct HttpEndpoint {
    int port = 37821;
    Str token;
    bool valid() const;
    Str host() const;
    Str path() const;
    Str url() const;
};
const QRegularExpression &connectionName();
Str channel(const Str &name);
Str version(const Bytes &bytes);
Str sourceVersion(const Str &project, const Str &file, const Bytes &bytes);
Str sourceText(const Bytes &bytes);
struct Edit {
    int start, length;
    Str replacement;
};
int position(const Str &source, int line, int column);
Edit replacement(const Str &project, const Str &file, const Bytes &source, const Json &args);
Bytes applyEdit(const Bytes &original, const Edit &edit);
Str member(const Project &p, const Json &args, const Json &state, bool forms = false);
Json readSource(const Project &p, const Str &file, const Json &args, const Str &scope);
Json overview(const Project &p, bool canWrite);
Json pack(const Project &p);
Project unpack(const Json &snapshot);
} // namespace e::mcp
