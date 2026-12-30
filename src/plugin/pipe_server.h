#pragma once

// Named-pipe command server: \\.\pipe\gta6director-<pid>. One client at a time; each request
// is one line and each reply is one line.

#include <functional>
#include <string>

namespace gta6d {

// Handles one request line and returns the reply line. Sets *stop to end the server after
// the reply has been sent.
using LineHandler = std::function<std::string(const std::string& line, bool* stop)>;

// Serves clients until a handler sets *stop or RequestUnload is called. Returns false if the pipe could not be created.
bool RunPipeServer(unsigned long pid, const LineHandler& handler);

// Wakes RunPipeServer so the plugin runs its normal clean unload path from the worker thread.
void RequestUnload();

// Whether a copy of the plugin serves that process already.
bool PipeServed(unsigned long pid);

}  // namespace gta6d
