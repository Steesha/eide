#pragma once
#include "compiler.hpp"

namespace e::test {
void expectRun(const Str &libraries,const Str &body,const Str &expected,const Bytes &input={});
void expectProject(const Project &p,const Str &expected,const Bytes &input={});
void zipTests();
void bitmapTests();
void commobjTests();
void consoleTests();
void imageconvertTests();
void cncnvTests();
void edbTests();
void ipcTests();
void threadsTests();
void mysqlTests();
void gridTests();
void chartTests();
void logoTests();
void iext6Tests();
void iext5Tests();
void xmlTests();
void sqliteTests();
void structuresTests();
}
