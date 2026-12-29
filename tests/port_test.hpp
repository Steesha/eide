#pragma once
#include "compiler.hpp"

namespace e::test {
void expectRun(const Str &libraries,const Str &body,const Str &expected,const Bytes &input={});
void expectNative(const Project &p,const Str &expected);
void supportTests();
void expectProject(const Project &p,const Str &expected,const Bytes &input={});
void zipTests();
void bitmapTests();
void commobjTests();
void consoleTests();
void imageconvertTests();
void cncnvTests();
void eapiTests();
void xmlrpcTests();
void openglTests();
void dropTests();
void directxTests();
void mmediaTests();
void filmTests();
void accordionTests();
void iconvTests();
void advancedTabsTests();
void richEditTests();
void imageGroupsTests();
void ogrelibTests();
void officeTests();
void iext2ExtrasTests();
void twainTests();
void speechTests();
void dataSourceTests();
void pop3Tests();
void xpTests();
void shellexTests();
void edbTests();
void ipcTests();
void threadsTests();
void mysqlTests();
void gridTests();
void chartTests();
void logoTests();
void iext6Tests();
void iext5Tests();
void figuresTests();
void codeeditTests();
void vectorframeTests();
void htmlviewTests();
void wedbTests();
void vclbaseTests();
void jediTests();
void extmenuTests();
void oaTests();
void scriptTests();
void xmlTests();
void sqliteTests();
void structuresTests();
}
