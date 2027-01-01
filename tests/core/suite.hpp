#pragma once

namespace e::tests {
void languageTests();
void projectTests();
void moduleTests();
void macroTests();
void foreignTests();
void valueTests();
void compilerTests();
void controlTests();
void exampleTests();
void imageTests();
void libraryTests();
void dependencyTests();
void legacyTests();

// These probes run with the same isolated SDK search path.
void textLibraryTests();
void mathLibraryTests();
} // namespace e::tests
