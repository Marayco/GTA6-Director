#pragma once

// Append-only text log beside the injected DLL. Safe to call from any thread.

#include <string>

namespace gta6d::log {

void Open(const std::wstring& path);
// The folder of that file; empty before it was opened.
std::wstring Folder();
void Line(const char* format, ...);
// Why a part of Director does nothing (core/health.h OffBook, whose part names these are): "off: <part>: <reason>", once
// for each reason, and "works again: <part>" when it is empty after one. WhyOff: the reason said last, empty for none.
void Off(const char* part, const std::string& reason);
std::string WhyOff(const char* part);
// The person's passes: pass.log beside the log, one line for each thing done in the editor and for how the film's
// people
// and vehicles stood against the film; also in the log as "pass: ...". Safe to call from any thread.
void Pass(const char* format, ...);
// A line written as the process ends (plugin/last_words.h): it does not wait for the log's lock,
// which the dying thread may hold itself.
void Fatal(const char* text);
// A line on a game that stands still (plugin/hang_watch.h), from that one thread: a thread that stands may hold the log's
// lock, so it is waited for a moment only, and the line is written all the same.
void Unwaited(const char* format, ...);
void Close();

}  // namespace gta6d::log
