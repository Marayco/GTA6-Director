#include "plugin/game_audio.h"

#include <windows.h>
#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <mmdeviceapi.h>
#include <wrl.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>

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
}  // namespace

bool CaptureGameAudio(uint32_t pid, double seconds, const std::function<SoundGoes(double)>& goes,
                      std::vector<int16_t>* stereo, std::string* error) {
  using Clock = std::chrono::steady_clock;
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
  hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM,
                          1000000, 0, &format, nullptr);
  if (FAILED(hr)) return Failed(error, "format", hr);
  ComPtr<IAudioCaptureClient> reader;
  hr = client->GetService(IID_PPV_ARGS(&reader));
  if (FAILED(hr)) return Failed(error, "reader", hr);
  stereo->clear();
  hr = client->Start();
  if (FAILED(hr)) return Failed(error, "start", hr);
  const auto begin = Clock::now();
  bool cancelled = false;
  while (SUCCEEDED(hr)) {
    const double t = std::chrono::duration<double>(Clock::now() - begin).count();
    const SoundGoes on = goes(t);
    if (on == SoundGoes::Stop) { cancelled = true; break; }
    UINT32 count = 0;
    while (SUCCEEDED(hr = reader->GetNextPacketSize(&count)) && count) {
      BYTE* bytes = nullptr;
      DWORD flags = 0;
      hr = reader->GetBuffer(&bytes, &count, &flags, nullptr, nullptr);
      if (FAILED(hr)) break;
      const size_t offset = stereo->size();
      stereo->resize(offset + count * 2);
      if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) std::memcpy(stereo->data() + offset, bytes, count * 4);
      hr = reader->ReleaseBuffer(count);
      if (FAILED(hr)) break;
    }
    if (on == SoundGoes::Enough || t >= seconds + 0.04) break;
    Sleep(5);
  }
  client->Stop();
  if (cancelled) return false;
  if (FAILED(hr)) return Failed(error, "read", hr);
  if (std::none_of(stereo->begin(), stereo->end(), [](int16_t v) { return v > 2 || v < -2; })) {
    *error = "The game produced no sound. Unmute it or turn off Game audio";
    return false;
  }
  return true;
}
}  // namespace gta6d

int RunAudioPass(const wchar_t* name, DWORD pid, DWORD samples) {
  using namespace gta6d;
  if (!samples || samples > 400000000) return 1;
  HANDLE mapping = OpenFileMappingW(FILE_MAP_WRITE, FALSE, name);
  if (!mapping) return 2;
  auto* data = static_cast<AudioPass*>(MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, sizeof(AudioPass) + samples * 2ull));
  if (!data) { CloseHandle(mapping); return 3; }
  std::vector<int16_t> pcm;
  std::string error;
  const bool ok = CaptureGameAudio(pid, samples / 96000.0, [&](double t) {
    InterlockedExchange(&data->milliseconds, static_cast<LONG>(t * 1000) + 1);
    const LONG stop = InterlockedCompareExchange(&data->stop, 0, 0);
    return stop == 0 ? SoundGoes::On : stop == 2 ? SoundGoes::Enough : SoundGoes::Stop;
  }, &pcm, &error);
  if (ok) {
    data->count = static_cast<DWORD>(std::min<size_t>(samples, pcm.size()));
    std::memcpy(data + 1, pcm.data(), data->count * 2ull);
  } else {
    std::snprintf(data->error, sizeof(data->error), "%s", error.c_str());
  }
  UnmapViewOfFile(data);
  CloseHandle(mapping);
  return ok ? 0 : 4;
}
