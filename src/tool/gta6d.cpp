// gta6d: the command-line side of the GTA6 Director live workflow.
//
// Every verb prints exactly one JSON object on stdout and exits 0 when "ok" is true.
// Run `gta6d help` for the verbs.

#include <windows.h>

#include <cstdio>
#include <cwchar>
#include <cwctype>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "core/attach_look.h"
#include "core/game_build.h"
#include "core/game_hosts.h"
#include "core/json.h"
#include "core/plugin_file.h"
#include "core/protocol.h"
#include "core/settings_io.h"
#include "tool/capture.h"
#include "tool/input.h"
#include "tool/pipe_client.h"
#include "tool/process.h"

namespace gta6d::tool {
bool PipeBatch(DWORD pid, DWORD timeout_ms, bool (*next_line)(void* ctx, std::string* line),
               void (*on_reply)(void* ctx, const std::string& reply), void* ctx, std::string* error);
}  // namespace gta6d::tool

namespace {

using gta6d::protocol::Reply;
using namespace gta6d::tool;

struct Args {
  std::wstring verb;
  std::map<std::wstring, std::wstring> options;
  std::set<std::wstring> flags;
  std::vector<std::wstring> rest;

  bool Has(const wchar_t* flag) const { return flags.count(flag) != 0; }
  std::wstring Get(const wchar_t* key, const wchar_t* fallback = L"") const {
    const auto it = options.find(key);
    return it == options.end() ? std::wstring(fallback) : it->second;
  }
  bool GetNumber(const wchar_t* key, uint64_t fallback, uint64_t* out) const {
    const auto it = options.find(key);
    if (it == options.end()) {
      *out = fallback;
      return true;
    }
    return gta6d::protocol::ParseU64(Narrow(it->second), out);
  }
};

const std::set<std::wstring> kFlags = {L"--kill", L"--screen", L"--right", L"--no-click",
                                       L"--as-invoker", L"--beside"};

bool ParseArgs(int argc, wchar_t** argv, Args* out, std::string* error) {
  if (argc < 2) {
    *error = "no verb given; try: gta6d help";
    return false;
  }
  out->verb = argv[1];
  bool literal = false;
  for (int i = 2; i < argc; ++i) {
    const std::wstring arg = argv[i];
    if (literal || arg.rfind(L"--", 0) != 0) {
      out->rest.push_back(arg);
    } else if (arg == L"--") {
      literal = true;
    } else if (kFlags.count(arg)) {
      out->flags.insert(arg);
    } else if (i + 1 < argc) {
      out->options[arg] = argv[++i];
    } else {
      *error = "option needs a value: " + Narrow(arg);
      return false;
    }
  }
  return true;
}

int Print(const std::string& json) {
  std::printf("%s\n", json.c_str());
  return json.rfind("{\"ok\":true", 0) == 0 ? 0 : 1;
}

int Fail(const std::string& message) { return Print(gta6d::protocol::Error(message)); }

// The game's image among a process's modules: a layer maps the Xbox Series executable as `<layer>-image-<hash>.dll`. The
// title's own libraries are mapped under such names too, some of them before it: it is the largest, and none of them
// comes near it (plugin/game_image.cpp).
constexpr uint32_t kSmallestGame = 64u << 20;

const ModuleEntry* FindGameImageIn(const std::vector<ModuleEntry>& modules) {
  const ModuleEntry* game = nullptr;
  for (const auto& m : modules) {
    if (m.size < kSmallestGame) continue;
    std::wstring name = m.name;
    for (auto& c : name) c = static_cast<wchar_t>(towlower(c));
    if (name.find(L"-image-") == std::wstring::npos || name.size() <= 4 || name.compare(name.size() - 4, 4, L".dll") != 0) continue;
    if (!game || m.size > game->size) game = &m;
  }
  return game;
}

std::vector<ModuleEntry> FindPluginsIn(const std::vector<ModuleEntry>& modules) {
  std::vector<ModuleEntry> found;
  for (const auto& m : modules) {
    if (m.name.size() >= 12 && _wcsnicmp(m.name.c_str(), L"gta6director", 12) == 0) found.push_back(m);
  }
  return found;
}

bool FindGameImage(DWORD pid, ModuleEntry* out) {
  std::vector<ModuleEntry> modules;
  if (!ListModules(pid, &modules)) return false;
  const ModuleEntry* game = FindGameImageIn(modules);
  if (game && out) *out = *game;
  return game != nullptr;
}

std::wstring DirectoryOf(const std::wstring& path) {
  const size_t slash = path.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring(L".") : path.substr(0, slash);
}

std::wstring FullPath(const std::wstring& path) {
  wchar_t buffer[MAX_PATH * 2]{};
  const DWORD n = GetFullPathNameW(path.c_str(), static_cast<DWORD>(std::size(buffer)), buffer, nullptr);
  return n > 0 && n < std::size(buffer) ? std::wstring(buffer, n) : path;
}

const gta6d::KnownBuild* BuildOfImagePath(const std::wstring& path) {
  if (path.empty()) return nullptr;
  FILE* file = nullptr;
  if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return nullptr;
  gta6d::ImageIdentity identity;
  const bool ok = gta6d::ReadWrappedImageIdentity(
      [&](uint64_t offset, void* out, size_t size) {
        return _fseeki64(file, static_cast<long long>(offset), SEEK_SET) == 0 && std::fread(out, 1, size, file) == size;
      },
      false, &identity);
  std::fclose(file);
  return ok ? gta6d::MatchBuild(identity) : nullptr;
}

// The supported-build verdict for a process: read from the header of the game's image in it (the
// file the layer mapped), or of its own executable when it holds none.
const gta6d::KnownBuild* BuildOfProcess(DWORD pid) {
  ModuleEntry image;
  const std::wstring path = FindGameImage(pid, &image) ? image.path : ProcessImagePath(pid);
  return BuildOfImagePath(path);
}

// Whether a process's own file was made out of the game.
bool MadeOfTheGamePath(const std::wstring& path) {
  FILE* file = nullptr;
  if (path.empty() || _wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) return false;
  const bool made = gta6d::NamesTheGame([&](uint64_t offset, void* out, size_t size) {
    return _fseeki64(file, static_cast<long long>(offset), SEEK_SET) == 0 && std::fread(out, 1, size, file) == size;
  });
  std::fclose(file);
  return made;
}

struct ProcessProbe {
  DWORD pid = 0;
  std::wstring exe_path;
  bool modules_ok = false;
  std::vector<ModuleEntry> modules;
  const gta6d::KnownBuild* build = nullptr;
  bool build_checked = false;
};

gta6d::HostSeen LookInto(DWORD pid, const std::wstring& exe, ProcessProbe* probe_out = nullptr) {
  ProcessProbe probe;
  probe.pid = pid;
  probe.modules_ok = ListModules(pid, &probe.modules);
  const DWORD mod_err = probe.modules_ok ? 0u : GetLastError();

  gta6d::HostSeen seen;
  seen.pid = pid;
  seen.exe = Narrow(exe);
  seen.readable = probe.modules_ok || mod_err != ERROR_ACCESS_DENIED;
  const ModuleEntry* game_img = probe.modules_ok ? FindGameImageIn(probe.modules) : nullptr;
  if (game_img) {
    seen.game = true;
  } else {
    probe.exe_path = ProcessImagePath(pid);
    probe.build = BuildOfImagePath(probe.exe_path);
    probe.build_checked = true;
    seen.game = probe.build != nullptr;
    seen.itself = !seen.game && MadeOfTheGamePath(probe.exe_path);
  }
  if (probe_out) *probe_out = std::move(probe);
  return seen;
}

// The process that is meant: --pid, or of those named --name (without it: of all the programs that run the game) the one
// that has the game in it.
bool FindHost(const Args& args, gta6d::HostChoice* host, std::string* error, ProcessProbe* probe_out = nullptr) {
  if (args.options.count(L"--pid")) {
    uint64_t value = 0;
    if (!args.GetNumber(L"--pid", 0, &value) || value == 0 || value > MAXDWORD) {
      *error = "bad --pid";
      return false;
    }
    const DWORD pid = static_cast<DWORD>(value);
    if (!ProcessRunning(pid)) {
      *error = "process " + std::to_string(pid) + " is not running";
      return false;
    }
    const std::wstring path = ProcessImagePath(pid);
    ProcessProbe probe;
    const size_t slash = path.find_last_of(L"\\/");
    const std::wstring leaf = slash == std::wstring::npos ? path : path.substr(slash + 1);
    *host = gta6d::ChooseHost({LookInto(pid, leaf, &probe)});
    if (probe.exe_path.empty()) probe.exe_path = path;
    if (probe_out) *probe_out = std::move(probe);
    return true;
  }
  const std::wstring name = args.Get(L"--name");
  std::vector<gta6d::HostSeen> seen;
  std::vector<ProcessProbe> probes;
  for (const ProcessEntry& process : RunningProcesses()) {
    if (name.empty() ? !gta6d::HostName(Narrow(process.name)).empty() : _wcsicmp(process.name.c_str(), name.c_str()) == 0) {
      ProcessProbe probe;
      seen.push_back(LookInto(process.pid, process.name, probe_out ? &probe : nullptr));
      if (probe_out) probes.push_back(std::move(probe));
    }
  }
  *host = gta6d::ChooseHost(seen);
  if (probe_out && host->pid) {
    for (auto& probe : probes) {
      if (probe.pid == host->pid) {
        *probe_out = std::move(probe);
        break;
      }
    }
  }
  return true;
}

// For the verbs that act on it. A program that was found by itself has to have the game in it: its launcher is none of
// ours. Only its window may be waited for, or closed, before that.
bool ResolvePid(const Args& args, DWORD* pid, std::string* error) {
  gta6d::HostChoice host;
  if (!FindHost(args, &host, error)) return false;
  const bool named = args.options.count(L"--pid") || args.options.count(L"--name");
  const bool early = args.verb == L"wait-window" || args.verb == L"close";
  if (!host.pid || (!host.game && !named && !early)) {
    *error = gta6d::WhyNotAttach(gta6d::LookAt(host));
    return false;
  }
  *pid = host.pid;
  return true;
}

// The copies of the plugin in a process: those that work (or are on their way in or out), and those that said they stay,
// idle, until the process ends (core/protocol.h kStaysSuffix).
struct Copies {
  std::vector<ModuleEntry> live;
  std::vector<ModuleEntry> stayed;
  std::string why;   // what the last of those could not take out
};

Copies CopiesFromPlugins(const std::vector<ModuleEntry>& plugins) {
  Copies copies;
  for (const ModuleEntry& module : plugins) {
    const std::wstring says = module.path + gta6d::protocol::kStaysSuffix;
    if (GetFileAttributesW(says.c_str()) == INVALID_FILE_ATTRIBUTES) {
      copies.live.push_back(module);
      continue;
    }
    copies.stayed.push_back(module);
    copies.why = "something of the game's";
    // The file is there a moment before what it says.
    for (int look = 0; look < 10; ++look) {
      if (look > 0) Sleep(30);
      FILE* file = nullptr;
      if (_wfopen_s(&file, says.c_str(), L"rb") != 0 || !file) continue;
      char text[256];
      const size_t got = std::fread(text, 1, sizeof(text), file);
      std::fclose(file);
      if (!got) continue;
      copies.why.assign(text, got);
      break;
    }
  }
  return copies;
}

Copies CopiesIn(DWORD pid) { return CopiesFromPlugins(FindPlugins(pid)); }

// What the plugin's answer to `ping` says of itself: whether it is on the game's script thread, and why not.
struct PluginState {
  bool hooked = false;
  std::string problem;
};

PluginState ReadPing(const std::string& ping) {
  PluginState state;
  gta6d::json::Value value;
  std::string error;
  if (!gta6d::json::Parse(ping, &value, &error)) return state;
  if (const auto* hooked = value.Find("hooked")) state.hooked = hooked->as_bool();
  if (const auto* problem = value.Find("problem")) state.problem = problem->as_string();
  return state;
}

// Removes earlier live copies of the plugin. Copies still loaded somewhere are locked and
// simply stay, and so does `keep`: the plugin about to be copied may have been handed in from
// this very folder.
void PruneLiveCopies(const std::wstring& live_dir, const std::wstring& keep) {
  WIN32_FIND_DATAW found{};
  const HANDLE search = FindFirstFileW((live_dir + L"\\gta6director-*.dll").c_str(), &found);
  if (search == INVALID_HANDLE_VALUE) return;
  do {
    const std::wstring path = live_dir + L"\\" + found.cFileName;
    if (_wcsicmp(path.c_str(), keep.c_str()) != 0 && DeleteFileW(path.c_str())) {
      DeleteFileW((path + gta6d::protocol::kStaysSuffix).c_str());
    }
  } while (FindNextFileW(search, &found));
  FindClose(search);
}

struct LoadedCopy {
  std::wstring copy;       // the file the game loaded
  std::wstring live_dir;
  const gta6d::KnownBuild* build = nullptr;
  PluginState state;
};

// Copies the plugin at `dll` into the live folder under a name of its own, loads that copy into the
// process and waits until it answers on its pipe. `tag` ends the copy's name: a copy named
// ...-bare.dll holds nothing of the level.
bool LoadCopy(DWORD pid, const std::wstring& dll, std::wstring live_dir, const std::wstring& tag, LoadedCopy* out,
              std::string* error) {
  // The game loads a private copy, so the build output is never locked by a running game
  // and can be rebuilt while the plugin is loaded.
  if (live_dir.empty()) live_dir = DirectoryOf(DirectoryOf(dll)) + L"\\live";
  live_dir = FullPath(live_dir);
  CreateDirectoryW(live_dir.c_str(), nullptr);
  PruneLiveCopies(live_dir, dll);
  if (tag.size() > 24 ||
      tag.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789") != std::wstring::npos) {
    *error = "--tag takes up to 24 small letters and digits";
    return false;
  }
  const std::wstring copy = live_dir + L"\\" + gta6d::CopyName(pid, GetTickCount64(), tag);
  if (!CopyFileW(dll.c_str(), copy.c_str(), FALSE)) {
    // Most of Windows takes no path of this length, the game's own loader among it.
    if (copy.size() >= MAX_PATH) {
      *error = "the folder's path is too long. Move Director into a shorter one, like C:\\GTA6-Director, and try again";
      return false;
    }
    *error = "cannot copy the plugin to " + Narrow(copy) + " (error " + std::to_string(GetLastError()) + ")";
    return false;
  }

  const gta6d::KnownBuild* build = BuildOfProcess(pid);
  if (!InjectLibrary(pid, copy, error)) {
    DeleteFileW(copy.c_str());
    return false;
  }

  // Loaded. Now the plugin either starts answering on its pipe or decides to leave. With little memory free it took up
  // to 22 s to start; nothing is lost by waiting, as a game that ends or a plugin that leaves is noticed below.
  const ULONGLONG started = GetTickCount64();
  const ULONGLONG deadline = started + 60000;
  bool told = false;
  int missing = 0;
  while (GetTickCount64() < deadline) {
    std::string reply;
    if (PipeRequest(pid, "ping", 500, &reply, error) && reply.rfind("{\"ok\":true", 0) == 0) {
      out->copy = copy;
      out->live_dir = live_dir;
      out->build = build;
      out->state = ReadPing(reply);
      return true;
    }
    if (!ProcessRunning(pid)) {
      *error = "the process exited during injection";
      return false;
    }
    bool there = false;
    for (const ModuleEntry& module : FindPlugins(pid)) there = there || _wcsicmp(module.path.c_str(), copy.c_str()) == 0;
    missing = there ? 0 : missing + 1;
    if (missing >= 3) {
      DeleteFileW(copy.c_str());
      const std::string log = Narrow(live_dir + L"\\gta6director.log");
      *error = build ? "the plugin unloaded itself during startup; see " + log
                     : "unsupported executable: the plugin refused this process and "
                       "unloaded itself; see " + log;
      return false;
    }
    if (!told && GetTickCount64() - started > 8000) {
      told = true;
      std::fputs("Director is loaded; the game is slow and it is still starting...\n", stderr);
    }
    Sleep(50);
  }
  *error = "Director was loaded but did not answer within a minute. Wait until the game runs smoothly, then try again; the log is " +
           Narrow(live_dir + L"\\gta6director.log");
  return false;
}

int Inject(const Args& args, DWORD pid) {
  // A copy that could not take its picture hook out stays in the process for good, without a
  // pipe (the hook's code lives in it), and says so: the next copy goes in next to it. --beside
  // does the same with one that says nothing.
  std::string ping, ping_error;
  const bool answers = PipeRequest(pid, "ping", 1000, &ping, &ping_error);
  const Copies copies = CopiesIn(pid);
  if (args.Has(L"--beside")) {
    if (answers) return Fail("a plugin answers in this process; use reload, or load and unload");
  } else if (!copies.live.empty()) {
    return Fail("plugin is already loaded (" + Narrow(copies.live.back().path) + "); " +
                (answers ? "use reload" : "it does not answer yet: give it a minute, or restart the game (inject --beside loads another)"));
  }
  const std::wstring dll = FullPath(args.Get(L"--dll"));
  if (args.Get(L"--dll").empty() || GetFileAttributesW(dll.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return Fail("plugin DLL not found; pass --dll <path to gta6director.dll>");
  }
  LoadedCopy loaded_now;
  std::string error;
  if (!LoadCopy(pid, dll, args.Get(L"--live-dir"), args.Get(L"--tag"), &loaded_now, &error)) return Fail(error);
  Reply reply;
  reply.Bool("ok", true)
      .U64("pid", pid)
      .Str("module", Narrow(loaded_now.copy))
      .Bool("supported", loaded_now.build != nullptr)
      .Str("build", loaded_now.build ? loaded_now.build->version : "unknown")
      .Bool("hooked", loaded_now.state.hooked)
      .Str("log", Narrow(loaded_now.live_dir + L"\\gta6director.log"));
  if (!loaded_now.state.problem.empty()) reply.Str("problem", loaded_now.state.problem);
  return Print(reply.Done());
}

std::string StaysText(const std::string& why) {
  // Its hook on the game's script function is still there: a new copy could not set its own.
  const bool hooked = why.find("script function") != std::string::npos;
  return "Director could not be taken out of the game cleanly (" + why + "). It stays there, idle, until the game is closed. " +
         (hooked ? "Restart the game before you load it again." : "You can load it again now.");
}

// 0: it is out. 1: it is not, and why. 2: it does nothing any more, but its code stays in the process.
int Eject(DWORD pid, bool quiet_if_absent, std::string* error) {
  const Copies before = CopiesIn(pid);
  if (before.live.empty()) {
    if (quiet_if_absent) return 0;
    *error = before.stayed.empty() ? std::string("plugin is not loaded") : StaysText(before.why);
    return 1;
  }
  std::string reply;
  if (!PipeRequest(pid, "unload", 5000, &reply, error)) return 1;
  // The plugin takes the soldiers it made out of the level before it goes: with two dozen of them
  // that took 5.5 s (measured 2026-12-08), and a wait of 5 s here left the game without a plugin. With little memory
  // free the game's scripts stand for ten seconds and more, and each part of the unload waits for them: 31 s in all
  // (2026-12-21). A quick unload is not waited for any longer than it takes.
  const ULONGLONG started = GetTickCount64();
  bool told = false;
  for (;;) {
    const Copies now = CopiesIn(pid);
    if (now.live.empty()) {
      if (now.stayed.size() <= before.stayed.size()) break;
      *error = StaysText(now.why);
      return 2;
    }
    if (GetTickCount64() - started > 150000) {
      *error = "Director is still on its way out of the game. Wait until the game runs smoothly again; if it stays like this, "
               "restart the game.";
      return 1;
    }
    if (!told && GetTickCount64() - started > 5000) {
      told = true;
      std::fputs("Director is on its way out; waiting for the game...\n", stderr);
    }
    Sleep(25);
  }
  // The private copies gta6d made, never the file in a mod loader's folder.
  for (const ModuleEntry& module : before.live) {
    if (gta6d::IsCopyOfTheTool(module.path)) DeleteFileW(module.path.c_str());
  }
  return 0;
}

int Status(const Args& args) {
  std::string error;
  gta6d::HostChoice host;
  ProcessProbe probe;
  FindHost(args, &host, &error, &probe);
  gta6d::AttachLook look = gta6d::LookAt(host);
  if (!look.running) {
    return Print(Reply()
                     .Bool("ok", true)
                     .Bool("running", false)
                     .Bool("several", look.several)
                     .Bool("loading", gta6d::StillLoading(look))
                     .Str("why", gta6d::WhyNotAttach(look))
                     .Done());
  }
  const DWORD pid = host.pid;
  const Copies copies = probe.modules_ok ? CopiesFromPlugins(FindPluginsIn(probe.modules)) : Copies{};
  const bool has_plugin = !copies.live.empty();
  std::string reply;
  const bool pipe = has_plugin && PipeRequest(pid, "ping", 1000, &reply, &error);
  const PluginState state = pipe ? ReadPing(reply) : PluginState();
  const std::wstring exe_path = probe.exe_path.empty() ? ProcessImagePath(pid) : probe.exe_path;
  const ModuleEntry* game_img = probe.modules_ok ? FindGameImageIn(probe.modules) : nullptr;
  const gta6d::KnownBuild* build = probe.build_checked ? probe.build : BuildOfImagePath(game_img ? game_img->path : exe_path);
  look.supported = build != nullptr;
  const std::string why = gta6d::WhyNotAttach(look);
  WindowInfo window;
  const bool has_window = FindMainWindow(pid, &window);
  Reply out;
  out.Bool("ok", true)
      .Bool("running", true)
      .U64("pid", pid)
      .Str("exe", Narrow(exe_path))
      .Str("host", look.host)
      .Bool("loading", gta6d::StillLoading(look))
      .Bool("supported", build != nullptr)
      .Str("build", build ? build->version : "unknown")
      .Bool("access", look.readable)
      .Bool("game", look.image)
      .Bool("loaded", has_plugin)
      .Bool("pipe", pipe)
      .Bool("hooked", state.hooked)
      .Bool("window", has_window);
  if (!why.empty()) out.Str("why", why);
  if (!state.problem.empty()) out.Str("problem", state.problem);
  if (!copies.stayed.empty()) out.Str("stayed", copies.why);
  if (has_plugin) out.Str("module", Narrow(copies.live.back().path));
  if (has_window) out.Str("title", Narrow(window.title));
  return Print(out.Done());
}

// Quotes one argument the way CommandLineToArgvW and the C runtime split a command line.
std::wstring QuoteArgument(const std::wstring& arg) {
  if (!arg.empty() && arg.find_first_of(L" \t\n\v\"") == std::wstring::npos) return arg;
  std::wstring out = L"\"";
  for (size_t i = 0;; ++i) {
    size_t backslashes = 0;
    while (i < arg.size() && arg[i] == L'\\') {
      ++i;
      ++backslashes;
    }
    if (i == arg.size()) {
      out.append(backslashes * 2, L'\\');  // they precede the closing quote
      break;
    }
    if (arg[i] == L'"') {
      out.append(backslashes * 2 + 1, L'\\');
    } else {
      out.append(backslashes, L'\\');
    }
    out.push_back(arg[i]);
  }
  out.push_back(L'"');
  return out;
}

int Launch(const Args& args) {
  const std::wstring exe = FullPath(args.Get(L"--exe"));
  if (args.Get(L"--exe").empty() || GetFileAttributesW(exe.c_str()) == INVALID_FILE_ATTRIBUTES) {
    return Fail("executable not found; pass --exe <path>");
  }
  const std::wstring cwd = args.options.count(L"--cwd") ? FullPath(args.Get(L"--cwd")) : DirectoryOf(exe);
  const bool wait_for_window = args.options.count(L"--wait-window") != 0;
  uint64_t wait_seconds = 0;
  if (wait_for_window &&
      (!args.GetNumber(L"--wait-window", 0, &wait_seconds) || wait_seconds == 0 || wait_seconds > 3600)) {
    return Fail("--wait-window takes 1..3600 seconds");
  }
  std::wstring command = QuoteArgument(exe);
  for (const auto& extra : args.rest) command += L" " + QuoteArgument(extra);

  // An executable flagged "Run as administrator" in its compatibility properties cannot be
  // started from an unelevated session without a prompt. Windows' RunAsInvoker layer starts
  // it with the caller's rights for this one launch; the flag itself is left alone. The tool,
  // the plugin and the game have to run at the same integrity level anyway, or injection,
  // the command pipe and synthetic input are all refused.
  if (args.Has(L"--as-invoker")) SetEnvironmentVariableW(L"__COMPAT_LAYER", L"RunAsInvoker");

  // The target gets no standard handles and no console of ours. By default Windows copies
  // this tool's standard handles into a child, and then a caller that captures gta6d's output
  // stays blocked on that pipe until the target exits, which for a game is the whole session.
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  PROCESS_INFORMATION process{};
  if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, DETACHED_PROCESS, nullptr,
                      cwd.c_str(), &startup, &process)) {
    const DWORD code = GetLastError();
    if (code == ERROR_ELEVATION_REQUIRED) {
      return Fail("the executable is set to run as administrator (error 740); pass --as-invoker "
                  "to start it without elevation");
    }
    return Fail("cannot start the executable (error " + std::to_string(code) + ")");
  }
  CloseHandle(process.hThread);
  const DWORD launched_pid = process.dwProcessId;
  if (!wait_for_window) {
    CloseHandle(process.hProcess);
    return Print(Reply().Bool("ok", true).U64("pid", launched_pid).Str("exe", Narrow(exe)).Done());
  }

  // Wait here, holding the process handle, so that a target which quits early can be
  // reported with its exit code, its lifetime and whatever it started on the way out.
  //
  // Some targets hand over: the first process starts a second one and exits (a launcher does). Then the second
  // process is the one to wait for, and the one whose pid is reported.
  const ULONGLONG started = GetTickCount64();
  const ULONGLONG deadline = started + wait_seconds * 1000;
  const auto json_list = [](const std::vector<std::string>& items) {
    std::string list = "[";
    for (const auto& item : items) {
      if (list.size() > 1) list.push_back(',');
      list += "\"" + gta6d::protocol::Escape(item) + "\"";
    }
    return list + "]";
  };
  const std::wstring exe_name = exe.substr(exe.find_last_of(L"\\/") + 1);
  HANDLE current = process.hProcess;
  DWORD pid = launched_pid;
  ULONGLONG current_started = started;
  std::vector<std::string> handovers;
  std::vector<ProcessEntry> children;
  const auto finish = [&](Reply& reply) {
    CloseHandle(current);
    reply.U64("pid", pid).U64("launched_pid", launched_pid).Raw("handovers", json_list(handovers));
    std::vector<std::string> names;
    for (const auto& child : children) {
      names.push_back(Narrow(child.name) + " (pid " + std::to_string(child.pid) + ")");
    }
    reply.Raw("children", json_list(names));
    return Print(reply.Done());
  };
  for (;;) {
    WindowInfo window;
    if (FindMainWindow(pid, &window) && window.client.right - window.client.left >= 320) {
      Reply reply;
      reply.Bool("ok", true)
          .Str("exe", Narrow(exe))
          .Str("title", Narrow(window.title))
          .U64("width", static_cast<uint64_t>(window.client.right - window.client.left))
          .U64("height", static_cast<uint64_t>(window.client.bottom - window.client.top))
          .U64("waited_ms", GetTickCount64() - started);
      return finish(reply);
    }
    const bool exited = WaitForSingleObject(current, 200) == WAIT_OBJECT_0;
    // A process keeps its parent's id after the parent is gone, so this still finds what
    // the process started in its last moments.
    children = ChildProcesses(pid);
    if (exited) {
      DWORD exit_code = 0;
      GetExitCodeProcess(current, &exit_code);
      const ULONGLONG ran = GetTickCount64() - current_started;
      char text[200];

      // Prefer a successor with the same file name; otherwise any child that is still alive.
      HANDLE next = nullptr;
      DWORD next_pid = 0;
      for (int pass = 0; pass < 2 && !next; ++pass) {
        for (const auto& child : children) {
          if (pass == 0 && _wcsicmp(child.name.c_str(), exe_name.c_str()) != 0) continue;
          const HANDLE handle =
              OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, child.pid);
          if (!handle) continue;
          if (WaitForSingleObject(handle, 0) == WAIT_TIMEOUT || pass == 0) {
            next = handle;
            next_pid = child.pid;
            break;
          }
          CloseHandle(handle);
        }
      }
      if (next) {
        sprintf_s(text, "pid %lu exited with exit code %lu (0x%lX) after %.1f s and handed over to pid %lu",
                  pid, exit_code, exit_code, static_cast<double>(ran) / 1000.0, next_pid);
        handovers.push_back(text);
        CloseHandle(current);
        current = next;
        pid = next_pid;
        current_started = GetTickCount64();
        children.clear();
        continue;
      }
      sprintf_s(text, "the process exited with exit code %lu (0x%lX) after %.1f s before showing a window",
                exit_code, exit_code, static_cast<double>(ran) / 1000.0);
      Reply reply;
      reply.Bool("ok", false).Str("error", text).U64("exit_code", exit_code).U64("ran_ms", ran);
      return finish(reply);
    }
    if (GetTickCount64() > deadline) {
      Reply reply;
      reply.Bool("ok", false).Str("error", "no window appeared in " + std::to_string(wait_seconds) +
                                               " s; the process is still running");
      return finish(reply);
    }
  }
}

std::string WindowJson(const WindowInfo& w) {
  return Reply()
      .Bool("ok", true)
      .Addr("hwnd", reinterpret_cast<uintptr_t>(w.hwnd))
      .Str("title", Narrow(w.title))
      .U64("width", static_cast<uint64_t>(w.client.right - w.client.left))
      .U64("height", static_cast<uint64_t>(w.client.bottom - w.client.top))
      .Bool("foreground", GetForegroundWindow() == w.hwnd)
      .Done();
}

int WaitWindow(const Args& args, DWORD pid) {
  uint64_t seconds = 0;
  if (!args.GetNumber(L"--timeout", 120, &seconds)) return Fail("bad --timeout");
  const ULONGLONG deadline = GetTickCount64() + seconds * 1000;
  for (;;) {
    WindowInfo window;
    if (FindMainWindow(pid, &window) && window.client.right - window.client.left >= 320) {
      return Print(WindowJson(window));
    }
    if (!ProcessRunning(pid)) return Fail("the process exited before showing a window");
    if (GetTickCount64() > deadline) return Fail("no window appeared in time");
    Sleep(250);
  }
}

int Close(const Args& args, DWORD pid) {
  uint64_t seconds = 0;
  if (!args.GetNumber(L"--timeout", 20, &seconds)) return Fail("bad --timeout");
  const HANDLE process = OpenProcess(SYNCHRONIZE | PROCESS_TERMINATE, FALSE, pid);
  if (!process) return Fail("cannot open process (error " + std::to_string(GetLastError()) + ")");
  WindowInfo window;
  if (FindMainWindow(pid, &window)) PostMessageW(window.hwnd, WM_CLOSE, 0, 0);
  bool exited = WaitForSingleObject(process, static_cast<DWORD>(seconds * 1000)) == WAIT_OBJECT_0;
  bool killed = false;
  if (!exited && args.Has(L"--kill")) {
    killed = TerminateProcess(process, 1) != 0;
    exited = killed && WaitForSingleObject(process, 10000) == WAIT_OBJECT_0;
  }
  CloseHandle(process);
  if (!exited) return Fail("the process is still running (pass --kill to terminate it)");
  return Print(Reply().Bool("ok", true).Bool("exited", true).Bool("killed", killed).Done());
}

int Shot(const Args& args, DWORD pid) {
  const std::wstring out = args.Get(L"--out");
  if (out.empty()) return Fail("pass --out <file.png>");
  uint64_t max_width = 0;
  if (!args.GetNumber(L"--max-width", 0, &max_width) || max_width > 16384) return Fail("bad --max-width");
  WindowInfo window;
  if (!FindMainWindow(pid, &window)) return Fail("the process has no visible window");
  CaptureResult result;
  std::string error;
  const std::wstring path = FullPath(out);
  if (!CaptureWindowPng(window.hwnd, path, static_cast<int>(max_width), args.Has(L"--screen"), &result,
                        &error)) {
    return Fail(error);
  }
  return Print(Reply()
                   .Bool("ok", true)
                   .Str("file", Narrow(path))
                   .U64("width", static_cast<uint64_t>(result.width))
                   .U64("height", static_cast<uint64_t>(result.height))
                   .Str("source", result.from_screen ? "screen" : "window")
                   .Done());
}

int Input(const Args& args, DWORD pid) {
  WindowInfo window;
  if (!FindMainWindow(pid, &window)) return Fail("the process has no visible window");
  if (!FocusWindow(window.hwnd)) return Fail("could not bring the window to the foreground");
  if (args.verb == L"focus") return Print(WindowJson(window));
  Sleep(80);

  std::string error;
  if (args.verb == L"key") {
    if (args.rest.empty()) return Fail("usage: gta6d key <name>... [--hold ms] [--gap ms]");
    uint64_t hold = 0;
    uint64_t gap = 0;
    if (!args.GetNumber(L"--hold", 70, &hold) || hold > 60000) return Fail("bad --hold");
    if (!args.GetNumber(L"--gap", 150, &gap) || gap > 60000) return Fail("bad --gap");
    for (size_t i = 0; i < args.rest.size(); ++i) {
      if (i) Sleep(static_cast<DWORD>(gap));
      if (!SendKey(args.rest[i], static_cast<DWORD>(hold), &error)) {
        return Fail(error + ": " + Narrow(args.rest[i]));
      }
    }
    return Print(Reply().Bool("ok", true).U64("keys", args.rest.size()).Done());
  }
  if (args.verb == L"type") {
    if (args.rest.size() != 1) return Fail("usage: gta6d type <text>");
    SendText(args.rest[0]);
    return Print(Reply().Bool("ok", true).U64("chars", args.rest[0].size()).Done());
  }
  if (args.verb == L"click") {
    uint64_t x = 0;
    uint64_t y = 0;
    if (args.rest.size() != 2 || !gta6d::protocol::ParseU64(Narrow(args.rest[0]), &x) ||
        !gta6d::protocol::ParseU64(Narrow(args.rest[1]), &y) || x > 100000 || y > 100000) {
      return Fail("usage: gta6d click <x> <y> [--right] [--no-click]   (client-area pixels)");
    }
    if (!SendPointer(window.hwnd, static_cast<int>(x), static_cast<int>(y), !args.Has(L"--no-click"),
                     args.Has(L"--right"))) {
      return Fail("could not move the pointer");
    }
    return Print(Reply().Bool("ok", true).U64("x", x).U64("y", y).Done());
  }
  return Fail("unknown input verb");
}

// Rebuilds one request line from argv, quoting what the plugin's tokenizer would split.
std::string JoinCommand(const std::vector<std::wstring>& parts) {
  std::string line;
  for (const auto& wide : parts) {
    const std::string part = Narrow(wide);
    if (!line.empty()) line.push_back(' ');
    if (!part.empty() && part.find_first_of(" \t\"\\") == std::string::npos) {
      line += part;
      continue;
    }
    line.push_back('"');
    for (const char c : part) {
      if (c == '"' || c == '\\') line.push_back('\\');
      line.push_back(c);
    }
    line.push_back('"');
  }
  return line;
}

// The settings of a new install, for the diagnostic: those that differ are listed in it.
int Defaults() {
  gta6d::json::Value value;
  std::string error;
  if (!gta6d::json::Parse(gta6d::SettingsToText(gta6d::Settings{}), &value, &error)) return Fail(error);
  return Print(Reply().Bool("ok", true).Raw("settings", gta6d::json::WriteLine(value)).Done());
}

int Help() {
  std::puts(
      "gta6d <verb> [options]      target: the program that has the game in it, among those that run it;\n"
      "                            --name exe: among those of that name; --pid N: that one\n"
      "\n"
      "  status                              is the game running, is the plugin loaded\n"
      "  defaults                            Director's settings as they are before anything is changed\n"
      "  launch --exe <path> [--cwd <dir>] [--as-invoker] [--wait-window s] [-- args...]\n"
      "                                      start an executable, print its pid; --as-invoker\n"
      "                                      declines a 'Run as administrator' flag;\n"
      "                                      --wait-window also waits for its main window and\n"
      "                                      reports the exit code if it quits first\n"
      "  wait-window [--timeout s]           wait for the main window\n"
      "  inject --dll <path> [--tag t]       load a private copy of the plugin (--beside: also next\n"
      "                                      to a copy that is loaded and does not answer)\n"
      "  eject                               unload the plugin, leave the game running\n"
      "  reload --dll <path>                 eject if loaded, then inject\n"
      "  cmd <command...> [--timeout ms]     send one command to the plugin, print the reply\n"
      "  batch [--timeout ms]                send newline-separated commands from stdin over one pipe\n"
      "  shot --out <png> [--max-width n] [--screen]\n"
      "  focus | key <name>... [--hold ms] [--gap ms] | type <text> | click <x> <y> [--right]\n"
      "  close [--timeout s] [--kill]        ask the game to close; --kill ends it if it does not\n"
      "\n"
      "Plugin commands (through cmd): ping, info, health, mods, r <addr> <len>, w <addr> <hex>,\n"
      "  str <addr> [max], q <addr>, scan <pattern> [section] [max],\n"
      "  find <hex> [max] [align] [rw|private|image|any], tick, native <id> [args],\n"
      "  game, cam, actor, log <text>, unload\n"
      "Addresses: 0x1234, game+0x1234 (the game's image), exe+0x1234, some.dll+0x10");
  return 0;
}

}  // namespace

int RunAudioPass(const wchar_t* name, DWORD pid, DWORD samples);
int RunAudioRing(const wchar_t* name, DWORD pid);

int wmain(int argc, wchar_t** argv) {
  if (argc == 5 && !wcscmp(argv[1], L"audio-pass"))
    return RunAudioPass(argv[2], wcstoul(argv[3], nullptr, 10), wcstoul(argv[4], nullptr, 10));
  if (argc == 4 && !wcscmp(argv[1], L"audio-ring"))
    return RunAudioRing(argv[2], wcstoul(argv[3], nullptr, 10));
  SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
  Args args;
  std::string error;
  if (!ParseArgs(argc, argv, &args, &error)) return Fail(error);
  const std::wstring& verb = args.verb;

  if (verb == L"help" || verb == L"--help" || verb == L"-h") return Help();
  if (verb == L"defaults") return Defaults();
  if (verb == L"status") return Status(args);
  if (verb == L"launch") return Launch(args);

  DWORD pid = 0;
  if (!ResolvePid(args, &pid, &error)) return Fail(error);

  if (verb == L"inject") return Inject(args, pid);
  if (verb == L"eject") {
    if (Eject(pid, false, &error) != 0) return Fail(error);
    return Print(Reply().Bool("ok", true).U64("pid", pid).Bool("loaded", false).Done());
  }
  if (verb == L"reload") {
    // One that stays, idle, does not keep the next out.
    if (Eject(pid, true, &error) == 1) return Fail(error);
    return Inject(args, pid);
  }
  if (verb == L"cmd") {
    if (args.rest.empty()) return Fail("usage: gta6d cmd <command...>");
    uint64_t timeout = 0;
    if (!args.GetNumber(L"--timeout", 30000, &timeout) || timeout > 600000) return Fail("bad --timeout");
    std::string reply;
    if (!PipeRequest(pid, JoinCommand(args.rest), static_cast<DWORD>(timeout), &reply, &error)) {
      return Fail(error);
    }
    return Print(reply);
  }
  if (verb == L"batch") {
    uint64_t timeout = 0;
    if (!args.GetNumber(L"--timeout", 30000, &timeout) || timeout > 600000) return Fail("bad --timeout");
    const auto read_line = [](void*, std::string* out) -> bool {
      char chunk[4096];
      for (;;) {
        out->clear();
        bool any = false;
        while (std::fgets(chunk, static_cast<int>(sizeof(chunk)), stdin)) {
          any = true;
          out->append(chunk);
          if (!out->empty() && out->back() == '\n') break;
        }
        if (!any) return false;
        while (!out->empty() && (out->back() == '\n' || out->back() == '\r')) out->pop_back();
        if (!out->empty()) return true;
      }
    };
    const auto write_reply = [](void*, const std::string& reply) {
      std::printf("%s\n", reply.c_str());
      std::fflush(stdout);
    };
    if (!PipeBatch(pid, static_cast<DWORD>(timeout), read_line, write_reply, nullptr, &error)) {
      return Fail(error);
    }
    return 0;
  }
  if (verb == L"wait-window") return WaitWindow(args, pid);
  if (verb == L"close") return Close(args, pid);
  if (verb == L"shot") return Shot(args, pid);
  if (verb == L"focus" || verb == L"key" || verb == L"type" || verb == L"click") return Input(args, pid);
  return Fail("unknown verb: " + Narrow(verb));
}
