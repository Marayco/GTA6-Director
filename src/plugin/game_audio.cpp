#include "plugin/game_audio.h"

#include "core/guarded_work.h"
#include "core/health.h"
#include "plugin/log.h"

#include <atomic>
#include <cstring>
#include <filesystem>
#include <cmath>
#include <mutex>
#include <objbase.h>
#include <thread>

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

struct GameAudioStream::Impl {
  HANDLE mapping = nullptr;
  AudioRingHeader* header = nullptr;
  HANDLE process = nullptr;
  HANDLE stop_event = nullptr;
  std::thread reader;
  std::atomic<bool> running{false};
  std::function<void(const int16_t*, size_t)> on_frames;
  mutable std::mutex err_mutex;
  std::string last_error;
};

bool GameAudioStream::Start(uint32_t pid, std::function<void(const int16_t*, size_t)> on_frames, std::string* error) {
  Stop();
  if (!GameAudioToolThere()) {
    if (error) *error = kNoTool;
    return false;
  }
  const auto exe = CompanionTool();
  GUID guid{};
  wchar_t name[48]{};
  if (FAILED(CoCreateGuid(&guid)) || !StringFromGUID2(guid, name, 48)) {
    if (error) *error = "Could not create audio ring mapping name";
    return false;
  }
  const DWORD cap = kAudioRingCapacityFrames;
  const DWORD bytes = static_cast<DWORD>(sizeof(AudioRingHeader)) + cap * 2u * sizeof(int16_t);
  HANDLE mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, bytes, name);
  auto* hdr = mapping ? static_cast<AudioRingHeader*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, bytes)) : nullptr;
  if (!hdr) {
    if (mapping) CloseHandle(mapping);
    if (error) *error = "Insufficient memory for retroactive audio ring";
    return false;
  }
  std::memset(hdr, 0, sizeof(AudioRingHeader));
  hdr->capacity_frames = cap;

  STARTUPINFOW startup{};
  startup.cb = sizeof(startup);
  PROCESS_INFORMATION pi{};
  std::wstring args = L"gta6d.exe audio-ring " + std::wstring(name) + L" " + std::to_wstring(pid);
  if (!CreateProcessW(exe.c_str(), args.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &pi)) {
    UnmapViewOfFile(hdr);
    CloseHandle(mapping);
    if (error) *error = "Could not launch gta6d.exe for retroactive audio";
    return false;
  }
  CloseHandle(pi.hThread);

  auto* impl = new Impl();
  impl->mapping = mapping;
  impl->header = hdr;
  impl->process = pi.hProcess;
  impl->stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  impl->on_frames = std::move(on_frames);
  impl->running.store(true, std::memory_order_release);
  impl_ = impl;

  impl->reader = std::thread([impl] {
    const int16_t* ring = reinterpret_cast<const int16_t*>(impl->header + 1);
    const uint64_t cap_frames = impl->header->capacity_frames;
    uint64_t read_pos = 0;
    std::vector<int16_t> scratch;
    while (WaitForSingleObject(impl->stop_event, 15) == WAIT_TIMEOUT) {
      const int64_t written = InterlockedCompareExchange64(&impl->header->write_frames, 0, 0);
      if (written > static_cast<int64_t>(read_pos)) {
        uint64_t avail = static_cast<uint64_t>(written) - read_pos;
        if (avail > cap_frames) {
          read_pos = static_cast<uint64_t>(written) - cap_frames;
          avail = cap_frames;
        }
        scratch.resize(static_cast<size_t>(avail) * 2u);
        const uint64_t start_idx = read_pos % cap_frames;
        const uint64_t first = std::min(avail, cap_frames - start_idx);
        std::memcpy(scratch.data(), ring + start_idx * 2u, static_cast<size_t>(first) * 2u * sizeof(int16_t));
        if (avail > first) {
          std::memcpy(scratch.data() + first * 2u, ring, static_cast<size_t>(avail - first) * 2u * sizeof(int16_t));
        }
        read_pos += avail;
        if (impl->on_frames) impl->on_frames(scratch.data(), static_cast<size_t>(avail));
      }
      if (WaitForSingleObject(impl->process, 0) == WAIT_OBJECT_0) {
        if (impl->header->error[0]) {
          std::lock_guard<std::mutex> lock(impl->err_mutex);
          impl->last_error = impl->header->error;
        }
        break;
      }
    }
    impl->running.store(false, std::memory_order_release);
  });
  return true;
}

void GameAudioStream::Stop() {
  if (!impl_) return;
  Impl* impl = impl_;
  impl_ = nullptr;
  if (impl->header) InterlockedExchange(&impl->header->stop, 1);
  if (impl->stop_event) SetEvent(impl->stop_event);
  if (impl->reader.joinable()) impl->reader.join();
  if (impl->process) {
    if (WaitForSingleObject(impl->process, 1500) == WAIT_TIMEOUT) TerminateProcess(impl->process, 0);
    CloseHandle(impl->process);
  }
  if (impl->stop_event) CloseHandle(impl->stop_event);
  if (impl->header) UnmapViewOfFile(impl->header);
  if (impl->mapping) CloseHandle(impl->mapping);
  delete impl;
}

bool GameAudioStream::Running() const { return impl_ && impl_->running.load(std::memory_order_acquire); }

std::string GameAudioStream::LastError() const {
  if (!impl_) return {};
  std::lock_guard<std::mutex> lock(impl_->err_mutex);
  return impl_->last_error;
}
}  // namespace gta6d
