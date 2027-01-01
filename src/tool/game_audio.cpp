#include "plugin/game_audio.h"

#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <avrt.h>
#include <mmdeviceapi.h>
#include <wrl.h>

#include <algorithm>
#include <cstdio>
#include <limits>

#include "core/sound_packets.h"

#pragma comment(lib, "avrt.lib")
#pragma comment(lib, "mmdevapi.lib")

namespace gta6d {
namespace {
using Microsoft::WRL::ComPtr;
using namespace Microsoft::WRL;

class Activation final : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IActivateAudioInterfaceCompletionHandler, FtmBase> {
 public:
  HANDLE ready = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ~Activation() { if (ready) CloseHandle(ready); }
  HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation*) override {
    SetEvent(ready);
    return S_OK;
  }
};

struct Apartment {
  HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

bool Failed(std::string* error, const char* operation, HRESULT hr) {
  char message[160];
  std::snprintf(message, sizeof(message), "Game audio %s failed (0x%08lX)", operation, static_cast<unsigned long>(hr));
  *error = message;
  return false;
}

struct Event {
  HANDLE handle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  ~Event() { if (handle) CloseHandle(handle); }
};

double Seconds() {
  LARGE_INTEGER now, rate;
  QueryPerformanceCounter(&now);
  QueryPerformanceFrequency(&rate);
  return static_cast<double>(now.QuadPart) / static_cast<double>(rate.QuadPart);
}

// This thread comes before the game's, for as long as this lives: it works for a few microseconds each 10 ms.
class Soon {
 public:
  Soon() {
    SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    DWORD task = 0;
    task_ = AvSetMmThreadCharacteristicsW(L"Pro Audio", &task);
  }
  ~Soon() {
    if (task_) AvRevertMmThreadCharacteristics(task_);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_NORMAL);
  }
  Soon(const Soon&) = delete;
  Soon& operator=(const Soon&) = delete;

 private:
  HANDLE task_ = nullptr;
};

// Records into `stereo` (room for `room` pairs) until `goes` has enough.
bool Record(uint32_t pid, int16_t* stereo, size_t room, const std::function<SoundGoes(double)>& goes, size_t* count,
            std::string* error, std::string* said) {
  Apartment apartment;
  if (FAILED(apartment.result)) return Failed(error, "initialization", apartment.result);
  AUDIOCLIENT_ACTIVATION_PARAMS params{};
  params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  params.ProcessLoopbackParams.TargetProcessId = pid;
  params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
  PROPVARIANT prop{};
  prop.vt = VT_BLOB;
  prop.blob.cbSize = sizeof(params);
  prop.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
  auto callback = Make<Activation>();
  if (!callback || !callback->ready) return Failed(error, "event", E_OUTOFMEMORY);
  ComPtr<IActivateAudioInterfaceAsyncOperation> op;
  HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
                                           &prop, callback.Get(), &op);
  if (FAILED(hr)) return Failed(error, "activation", hr);
  if (WaitForSingleObject(callback->ready, 5000) != WAIT_OBJECT_0) return Failed(error, "activation", E_PENDING);
  ComPtr<IUnknown> result;
  HRESULT activated = E_FAIL;
  hr = op->GetActivateResult(&activated, &result);
  if (FAILED(hr) || FAILED(activated)) return Failed(error, "loopback", FAILED(hr) ? hr : activated);
  ComPtr<IAudioClient> client;
  hr = result.As(&client);
  if (FAILED(hr)) return Failed(error, "client", hr);
  WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
  hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                          AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                          1000000, 0, &format, nullptr);
  if (FAILED(hr)) return Failed(error, "format", hr);
  const Event piece;   // Windows says when one is there
  if (!piece.handle || FAILED(hr = client->SetEventHandle(piece.handle))) return Failed(error, "event", piece.handle ? hr : E_OUTOFMEMORY);
  ComPtr<IAudioCaptureClient> reader;
  hr = client->GetService(IID_PPV_ARGS(&reader));
  if (FAILED(hr)) return Failed(error, "reader", hr);
  // It is read at once, however busy the game keeps the PC: Windows keeps 30 ms for a reader (core/sound_packets.h).
  const Soon soon;
  hr = client->Start();
  if (FAILED(hr)) return Failed(error, "start", hr);
  const double begin = Seconds();
  SoundPackets into(stereo, room);
  bool cancelled = false;
  while (SUCCEEDED(hr)) {
    const double t = Seconds() - begin;
    const SoundGoes on = goes(t);
    if (on == SoundGoes::Stop) { cancelled = true; break; }
    UINT32 frames = 0;
    while (SUCCEEDED(hr = reader->GetNextPacketSize(&frames)) && frames) {
      BYTE* bytes = nullptr;
      DWORD flags = 0;
      UINT64 heard = 0;   // in 100 ns, by the clock Seconds() has
      hr = reader->GetBuffer(&bytes, &frames, &flags, nullptr, &heard);
      if (FAILED(hr)) break;
      const bool told = heard != 0 && !(flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR);
      into.Add(flags & AUDCLNT_BUFFERFLAGS_SILENT ? nullptr : reinterpret_cast<const int16_t*>(bytes), frames,
               told ? static_cast<double>(heard) / 1e7 - begin : std::numeric_limits<double>::quiet_NaN(), Seconds() - begin);
      hr = reader->ReleaseBuffer(frames);
      if (FAILED(hr)) break;
    }
    if (on == SoundGoes::Enough || into.count() >= room) break;
    WaitForSingleObject(piece.handle, 5);
  }
  client->Stop();
  if (cancelled) return false;
  if (FAILED(hr)) return Failed(error, "read", hr);
  *count = into.count();
  if (into.holes() > 0) {
    char text[120];
    std::snprintf(text, sizeof(text), "the recorder was late %d time%s and missed %.0f ms", into.holes(), into.holes() == 1 ? "" : "s", into.missed() * 1000);
    *said = text;
  }
  if (std::none_of(stereo, stereo + 2 * *count, [](int16_t v) { return v > 2 || v < -2; })) {
    *error = "The game produced no sound. Unmute it or turn off Game audio";
    return false;
  }
  return true;
}
}  // namespace
}  // namespace gta6d

int RunAudioPass(const wchar_t* name, DWORD pid, DWORD samples) {
  using namespace gta6d;
  if (!samples || samples > 400000000) return 1;
  HANDLE mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, name);
  if (!mapping) return 2;
  auto* data = static_cast<AudioPass*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(AudioPass) + samples * 2ull));
  if (!data) { CloseHandle(mapping); return 3; }
  std::string error, said;
  size_t count = 0;
  const bool ok = Record(pid, reinterpret_cast<int16_t*>(data + 1), samples / 2, [&](double t) {
    InterlockedExchange(&data->milliseconds, static_cast<LONG>(t * 1000) + 1);
    const LONG stop = InterlockedCompareExchange(&data->stop, 0, 0);
    return stop == 0 ? SoundGoes::On : stop == 2 ? SoundGoes::Enough : SoundGoes::Stop;
  }, &count, &error, &said);
  data->count = ok ? static_cast<DWORD>(count * 2) : 0;
  std::snprintf(data->error, sizeof(data->error), "%s", ok ? said.c_str() : error.c_str());
  UnmapViewOfFile(data);
  CloseHandle(mapping);
  return ok ? 0 : 4;
}

int RunAudioRing(const wchar_t* name, DWORD pid) {
  using namespace gta6d;
  using Microsoft::WRL::ComPtr;
  using Microsoft::WRL::Make;

  HANDLE mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, name);
  if (!mapping) return 2;
  const DWORD cap = kAudioRingCapacityFrames;
  const DWORD bytes = static_cast<DWORD>(sizeof(AudioRingHeader)) + cap * 2u * sizeof(int16_t);
  auto* hdr = static_cast<AudioRingHeader*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, bytes));
  if (!hdr) {
    CloseHandle(mapping);
    return 3;
  }
  const DWORD ring_cap = hdr->capacity_frames > 0 && hdr->capacity_frames <= cap ? hdr->capacity_frames : cap;
  int16_t* ring = reinterpret_cast<int16_t*>(hdr + 1);
  HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE, pid);

  std::string error;
  auto finish = [&](int code) {
    if (!error.empty()) std::snprintf(hdr->error, sizeof(hdr->error), "%s", error.c_str());
    InterlockedExchange(&hdr->alive, 0);
    if (parent) CloseHandle(parent);
    UnmapViewOfFile(hdr);
    CloseHandle(mapping);
    return code;
  };

  Apartment apartment;
  if (FAILED(apartment.result)) { Failed(&error, "initialization", apartment.result); return finish(4); }
  AUDIOCLIENT_ACTIVATION_PARAMS params{};
  params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
  params.ProcessLoopbackParams.TargetProcessId = pid;
  params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
  PROPVARIANT prop{};
  prop.vt = VT_BLOB;
  prop.blob.cbSize = sizeof(params);
  prop.blob.pBlobData = reinterpret_cast<BYTE*>(&params);
  auto callback = Make<Activation>();
  if (!callback || !callback->ready) { Failed(&error, "event", E_OUTOFMEMORY); return finish(4); }
  ComPtr<IActivateAudioInterfaceAsyncOperation> op;
  HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
                                           &prop, callback.Get(), &op);
  if (FAILED(hr)) { Failed(&error, "activation", hr); return finish(4); }
  if (WaitForSingleObject(callback->ready, 5000) != WAIT_OBJECT_0) { Failed(&error, "activation", E_PENDING); return finish(4); }
  ComPtr<IUnknown> result;
  HRESULT activated = E_FAIL;
  hr = op->GetActivateResult(&activated, &result);
  if (FAILED(hr) || FAILED(activated)) { Failed(&error, "loopback", FAILED(hr) ? hr : activated); return finish(4); }
  ComPtr<IAudioClient> client;
  hr = result.As(&client);
  if (FAILED(hr)) { Failed(&error, "client", hr); return finish(4); }
  WAVEFORMATEX format{WAVE_FORMAT_PCM, 2, 48000, 192000, 4, 16, 0};
  hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED,
                          AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_EVENTCALLBACK,
                          1000000, 0, &format, nullptr);
  if (FAILED(hr)) { Failed(&error, "format", hr); return finish(4); }
  const Event piece;
  if (!piece.handle || FAILED(hr = client->SetEventHandle(piece.handle))) { Failed(&error, "event", piece.handle ? hr : E_OUTOFMEMORY); return finish(4); }
  ComPtr<IAudioCaptureClient> reader;
  hr = client->GetService(IID_PPV_ARGS(&reader));
  if (FAILED(hr)) { Failed(&error, "reader", hr); return finish(4); }

  const Soon soon;
  hr = client->Start();
  if (FAILED(hr)) { Failed(&error, "start", hr); return finish(4); }
  InterlockedExchange(&hdr->alive, 1);

  uint64_t write_pos = 0;
  while (SUCCEEDED(hr) && InterlockedCompareExchange(&hdr->stop, 0, 0) == 0) {
    if (parent && WaitForSingleObject(parent, 0) == WAIT_OBJECT_0) break;
    UINT32 frames = 0;
    while (SUCCEEDED(hr = reader->GetNextPacketSize(&frames)) && frames) {
      BYTE* bytes_ptr = nullptr;
      DWORD flags = 0;
      hr = reader->GetBuffer(&bytes_ptr, &frames, &flags, nullptr, nullptr);
      if (FAILED(hr)) break;
      const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
      const int16_t* src = reinterpret_cast<const int16_t*>(bytes_ptr);
      uint32_t left = frames;
      uint32_t src_off = 0;
      while (left > 0) {
        const uint64_t idx = write_pos % ring_cap;
        const uint32_t chunk = static_cast<uint32_t>(std::min<uint64_t>(left, ring_cap - idx));
        if (silent) {
          std::memset(ring + idx * 2u, 0, static_cast<size_t>(chunk) * 2u * sizeof(int16_t));
        } else {
          std::memcpy(ring + idx * 2u, src + src_off * 2u, static_cast<size_t>(chunk) * 2u * sizeof(int16_t));
        }
        write_pos += chunk;
        src_off += chunk;
        left -= chunk;
      }
      InterlockedExchange64(&hdr->write_frames, static_cast<LONG64>(write_pos));
      hr = reader->ReleaseBuffer(frames);
      if (FAILED(hr)) break;
    }
    WaitForSingleObject(piece.handle, 10);
  }
  client->Stop();
  if (FAILED(hr)) Failed(&error, "read", hr);
  return finish(SUCCEEDED(hr) ? 0 : 4);
}
