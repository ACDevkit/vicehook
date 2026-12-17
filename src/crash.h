// crash.cpp: ViceHook-crash.txt when the game dies of an exception nothing handled.
#pragma once
#include <string>

// Writes the report to PATH on a crash; EXTRA (may be null) adds lines: the plugins and the last natives.
void crashReportStart(const std::wstring& path, std::string (*extra)());
// Puts the report's filter back in front if another took its place, and calls that one after it. True when it did.
bool crashReportReclaim();
