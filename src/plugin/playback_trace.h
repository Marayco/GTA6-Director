#pragma once

namespace gta6d::log {
// Opt in by placing gta6director.log.trace beside the live DLL before startup.
// QPC timestamps share a clock with Windows Python time.perf_counter().
bool Tracing();
void Trace(const char* format, ...);
}  // namespace gta6d::log
