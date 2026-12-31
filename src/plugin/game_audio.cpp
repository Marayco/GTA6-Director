#include "plugin/game_audio.h"

#include "core/guarded_work.h"
#include "core/health.h"
#include "plugin/log.h"

#include <filesystem>
#include <cmath>
#include <objbase.h>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace gta6d {
namespace {

// gta6d.exe: in the tool folder next to the plugin's own (a build, the download), or, for the plugin of a mod loader,
// in the gta6director folder beside it.
std::filesystem::path CompanionTool() {
  wchar_t path[32768]{};
  GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, 32768);
  auto folder = std::filesystem::path(path).parent_path();
  if (folder.filename() == L".vise-hot") folder = folder.parent_path();   // where VISE keeps the copies it can swap
  const auto beside = folder / L"gta6director" / L"gta6d.exe";
  std::error_code none;
  return std::filesystem::exists(beside, none) ? beside : folder.parent_path() / L"tool" / L"gta6d.exe";
}

}  // namespace

const char* const kNoTool = "gta6d.exe is not where the plugin looks for it";

bool GameAudioToolThere() {
  std::error_code none;
  return std::filesystem::exists(CompanionTool(), none);
}

// Windows suppresses this game's own output when loopback runs inside the game.
// Have the companion tool record just this process tree, with no audio on disk.
bool CaptureGameAudio(uint32_t pid, double seconds, const std::function<SoundGoes(double)>& goes,
                      std::vector<int16_t>* stereo, std::string* error) {
  if (!(seconds > 0 && seconds <= 400000000.0 / 96000)) {
    *error = "Choose a shorter range for game audio";
    return false;
  }
  const auto exe = CompanionTool();
  log::Off(health::part::kSound, GameAudioToolThere() ? std::string() : kNoTool);
  GUID guid{};
  wchar_t name[48]{};
  if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 48)) {
    *error = "Could not start game audio";
    return false;
  }
  const DWORD samples = static_cast<DWORD>(std::ceil(seconds * 48000)) * 2;
  const DWORD bytes = static_cast<DWORD>(sizeof(AudioPass)) + samples * 2;
  HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, name);
  auto* data = mapping ? static_cast<AudioPass*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, bytes)) : nullptr;
  if (!data) {
    if (mapping) CloseHandle(mapping);
    *error = "Insufficient memory for game audio";
    return false;
  }
  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION process{};
  auto args = L"gta6d.exe audio-pass " + std::wstring(name) + L" " + std::to_wstring(pid) + L" " + std::to_wstring(samples);
  bool ok = false;
  if (CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &process)) {
    const auto deadline = GetTickCount64() + static_cast<ULONGLONG>(seconds * 1000) + 10000;
    LONG last = 0;
    bool stopped = false;
    while (WaitForSingleObject(process.hProcess, 4) == WAIT_TIMEOUT) {
      const LONG now = InterlockedCompareExchange(&data->milliseconds, 0, 0);
      const bool late = GetTickCount64() > deadline;
      const SoundGoes on = late ? SoundGoes::Stop : now != last ? goes((now - 1) / 1000.0) : SoundGoes::On;
      if (on == SoundGoes::Stop) {
        InterlockedExchange(&data->stop, 1);
        stopped = true;
        if (late) *error = "Game audio timed out";
        break;
      }
      if (on == SoundGoes::Enough) InterlockedExchange(&data->stop, 2);   // it hands over what it has, and ends
      last = now;
    }
    if (!stopped) {
      if (data->count && data->count <= samples) {
        const auto* pcm = reinterpret_cast<const int16_t*>(data + 1);
        ok = RunWork([&] { stereo->assign(pcm, pcm + data->count); });   // hundreds of megabytes for a long film
        if (!ok) *error = "there was not enough memory for the game's sound";
        else if (data->error[0]) log::Line("game sound: %s", data->error);
      } else {
        *error = data->error[0] ? data->error : "Game audio unavailable. Update gta6d.exe or disable Game audio";
      }
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
  } else {
    *error = "Could not launch gta6d.exe for game audio";
  }
  UnmapViewOfFile(data);
  CloseHandle(mapping);
  return ok;
}
}  // namespace gta6d
