#pragma once
#include "compiler.hpp"
#include "dependencies.hpp"
#include <QTemporaryDir>

namespace e::tests {
void test(bool ok, const Str &s);
template <class F> void reject(F f, const Str &s) {
    try {
        f();
    } catch (const Error &e) {
        test(e.message.contains(s), s + "  实际为 " + e.message);
        return;
    }
    fail("没有报告预期错误 " + s);
}

Project windowWithControls(const Str &name);
Project console(const Str &body);
Str run(const Project &p, QStringList arguments = {}, int code = 0, Bytes input = {}, bool debug = false);
} // namespace e::tests
