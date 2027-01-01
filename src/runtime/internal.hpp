#pragma once
#include "rt.hpp"

// Only functions called across runtime components belong here. Generated
// programs continue to import the individual C symbols directly.
namespace e::rt {
Object *binaryAsText(const QByteArray &data);
bool testingRequested();
} // namespace e::rt
extern "C" {
e::rt::i32 e_cmp(e::rt::Object *a, e::rt::Object *b);
void e_print(e::rt::Object *value, e::rt::i32 end);
}
