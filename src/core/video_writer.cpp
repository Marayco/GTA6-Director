#include "core/video_writer.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <codecapi.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <sstream>
#include <thread>
#include <utility>

#include "core/over_rows.h"

#pragma comment(lib, "mfplat.lib")
#pragma comment(lib, "mfreadwrite.lib")
#pragma comment(lib, "mfuuid.lib")
#pragma comment(lib, "ole32.lib")

namespace gta6d {
namespace {

template <typename T>
void Release(T*& object) {
  if (object) {
    object->Release();
    object = nullptr;
  }
}

bool DiskFull(HRESULT code) {
  return code == HRESULT_FROM_WIN32(ERROR_DISK_FULL) || code == HRESULT_FROM_WIN32(ERROR_HANDLE_DISK_FULL);
}

std::string Failure(const char* what, HRESULT code) {
  if (DiskFull(code)) return "the disk is full";
  if (code == E_OUTOFMEMORY) return "there was not enough memory";
  char text[160];
  std::snprintf(text, sizeof(text), "%s (0x%08lX)", what, static_cast<unsigned long>(code));
  return text;
}

// Single-pass BT.709 fixed-point RGB -> NV12 (studio range 16..235 / 16..240) directly into caller-owned Y and UV
// planes, reading each source row once and respecting arbitrary stride_width >= width.
void RgbToNv12Into(const uint8_t* rgb, uint32_t width, uint32_t height, uint32_t stride_width, uint8_t* y_plane,
                   uint8_t* uv_plane) {
  const uint32_t pairs = height / 2u;
  const uint32_t even_width = width & ~1u;
  if (!rgb || !pairs || !even_width || stride_width < even_width) return;
  const size_t src_row = static_cast<size_t>(stride_width) * 3;
  OverRows(pairs, [&](uint32_t first, uint32_t last) {
    for (uint32_t pair = first; pair < last; ++pair) {
      const uint8_t* upper = rgb + static_cast<size_t>(pair) * 2 * src_row;
      const uint8_t* lower = upper + src_row;
      uint8_t* y0 = y_plane + static_cast<size_t>(pair) * 2 * width;
      uint8_t* y1 = y0 + width;
      uint8_t* uv = uv_plane + static_cast<size_t>(pair) * width;
      for (uint32_t x = 0; x < even_width; x += 2, upper += 6, lower += 6) {
        const int r00 = upper[0], g00 = upper[1], b00 = upper[2];
        const int r01 = upper[3], g01 = upper[4], b01 = upper[5];
        const int r10 = lower[0], g10 = lower[1], b10 = lower[2];
        const int r11 = lower[3], g11 = lower[4], b11 = lower[5];
        y0[x] = static_cast<uint8_t>((1081344 + 11967 * r00 + 40252 * g00 + 4063 * b00) >> 16);
        y0[x + 1] = static_cast<uint8_t>((1081344 + 11967 * r01 + 40252 * g01 + 4063 * b01) >> 16);
        y1[x] = static_cast<uint8_t>((1081344 + 11967 * r10 + 40252 * g10 + 4063 * b10) >> 16);
        y1[x + 1] = static_cast<uint8_t>((1081344 + 11967 * r11 + 40252 * g11 + 4063 * b11) >> 16);
        const int r4 = r00 + r01 + r10 + r11;
        const int g4 = g00 + g01 + g10 + g11;
        const int b4 = b00 + b01 + b10 + b11;
        uv[x] = static_cast<uint8_t>((33685504 - 6593 * r4 - 22190 * g4 + 28783 * b4) >> 18);
        uv[x + 1] = static_cast<uint8_t>((33685504 + 28783 * r4 - 26142 * g4 - 2641 * b4) >> 18);
      }
    }
  });
}

// Windows N and KN come without Media Foundation. Its two libraries are asked for only when something of them is first
// called (/DELAYLOAD, scripts/build.ps1), or the plugin and the tool would not start there; and nothing of them is
// called before they were found here. They stay loaded.
bool MediaFoundationThere() {
  static const bool there = LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) != nullptr &&
                            LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32) != nullptr;
  return there;
}

// The card's encoder gave up at a frame: the processor's is used from then on.
std::atomic<bool> g_card_gave_up{false};

// Media Foundation on this thread, for as long as the object lives.
class Session {
 public:
  Session() {
    if (!MediaFoundationThere()) return;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    com_ = SUCCEEDED(com);   // a thread that already has COM its own way keeps it
    started_ = SUCCEEDED(MFStartup(MF_VERSION, MFSTARTUP_LITE));
  }
  ~Session() {
    if (started_) MFShutdown();
    if (com_) CoUninitialize();
  }
  bool ok() const { return started_; }
  static const char* Problem() {
    return MediaFoundationThere() ? "Windows' Media Foundation did not start"
                                  : "Windows' Media Feature Pack is not installed: install it, or export PNG frames";
  }

 private:
  bool com_ = false;
  bool started_ = false;
};

bool VideoType(const GUID& subtype, uint32_t width, uint32_t height, uint32_t fps, IMFMediaType** out) {
  IMFMediaType* type = nullptr;
  if (FAILED(MFCreateMediaType(&type))) return false;
  const bool ok = SUCCEEDED(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video)) &&
                  SUCCEEDED(type->SetGUID(MF_MT_SUBTYPE, subtype)) &&
                  SUCCEEDED(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive)) &&
                  SUCCEEDED(MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height)) &&
                  SUCCEEDED(MFSetAttributeRatio(type, MF_MT_FRAME_RATE, fps, 1)) &&
                  SUCCEEDED(MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1)) &&
                  SUCCEEDED(type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709)) &&
                  SUCCEEDED(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
  if (!ok) {
    type->Release();
    return false;
  }
  *out = type;
  return true;
}

// Standard Media Foundation FourCC GUID for HEVC ('HEVC') so all SDK versions compile cleanly.
constexpr GUID kMfVideoFormatHevc = {
    0x43564548, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xAA, 0x00, 0x38, 0x9B, 0x71}};

constexpr uint32_t kHevcProfileMain = 1;  // eAVEncH265VProfile_Main_420_8

bool FileExistsW(const std::wstring& path) {
  if (path.empty()) return false;
  const DWORD attr = GetFileAttributesW(path.c_str());
  return attr != INVALID_FILE_ATTRIBUTES && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring DirectoryOf(const std::wstring& file) {
  const size_t slash = file.find_last_of(L"\\/");
  return slash == std::wstring::npos ? std::wstring() : file.substr(0, slash);
}

std::wstring FindToolExecutable(const wchar_t* name) {
  HMODULE mod = nullptr;
  if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&FindToolExecutable), &mod)) {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD len = GetModuleFileNameW(mod, buf, static_cast<DWORD>(std::size(buf)));
    if (len > 0 && len < std::size(buf)) {
      const std::wstring candidate = DirectoryOf(std::wstring(buf, len)) + L"\\" + name;
      if (FileExistsW(candidate)) return candidate;
    }
  }
  {
    wchar_t buf[MAX_PATH * 2] = {};
    const DWORD len = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    if (len > 0 && len < std::size(buf)) {
      const std::wstring candidate = DirectoryOf(std::wstring(buf, len)) + L"\\" + name;
      if (FileExistsW(candidate)) return candidate;
    }
  }
  {
    wchar_t local_app[MAX_PATH * 2] = {};
    const DWORD len = GetEnvironmentVariableW(L"LOCALAPPDATA", local_app, static_cast<DWORD>(std::size(local_app)));
    if (len > 0 && len < std::size(local_app)) {
      const std::wstring candidate = std::wstring(local_app, len) + L"\\GTA6 Director\\" + name;
      if (FileExistsW(candidate)) return candidate;
    }
  }
  {
    wchar_t found[MAX_PATH * 2] = {};
    const DWORD len = SearchPathW(nullptr, name, nullptr, static_cast<DWORD>(std::size(found)), found, nullptr);
    if (len > 0 && len < std::size(found)) return std::wstring(found, len);
  }
  return {};
}

std::wstring FindFfprobeExecutable() {
  const std::wstring ffmpeg = FindFfmpegExecutable();
  if (!ffmpeg.empty()) {
    const std::wstring sibling = DirectoryOf(ffmpeg) + L"\\ffprobe.exe";
    if (FileExistsW(sibling)) return sibling;
  }
  return FindToolExecutable(L"ffprobe.exe");
}

std::wstring QuoteWinArg(const std::wstring& arg) {
  if (arg.empty()) return L"\"\"";
  if (arg.find_first_of(L" \t\"") == std::wstring::npos) return arg;
  std::wstring out = L"\"";
  size_t slashes = 0;
  for (wchar_t ch : arg) {
    if (ch == L'\\') {
      ++slashes;
    } else if (ch == L'"') {
      out.append(slashes * 2 + 1, L'\\');
      out.push_back(L'"');
      slashes = 0;
    } else {
      out.append(slashes, L'\\');
      slashes = 0;
      out.push_back(ch);
    }
  }
  out.append(slashes * 2, L'\\');
  out.push_back(L'"');
  return out;
}

std::wstring BuildCmdLine(const std::wstring& exe, const std::vector<std::wstring>& args) {
  std::wstring cmd = QuoteWinArg(exe);
  for (const std::wstring& a : args) {
    cmd.push_back(L' ');
    cmd += QuoteWinArg(a);
  }
  return cmd;
}

std::string ReadLogTail(const std::wstring& log_path) {
  if (log_path.empty()) return {};
  std::ifstream in(std::filesystem::path(log_path), std::ios::binary);
  if (!in) return {};
  std::string all((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  while (!all.empty() && (all.back() == '\r' || all.back() == '\n' || all.back() == ' ')) all.pop_back();
  if (all.size() > 360) all = all.substr(all.size() - 360);
  for (char& c : all) {
    if (c == '\r' || c == '\n') c = ' ';
  }
  return all;
}

bool WriteAllToHandle(HANDLE h, const void* data, size_t bytes) {
  const uint8_t* p = static_cast<const uint8_t*>(data);
  size_t left = bytes;
  while (left > 0) {
    const DWORD chunk = static_cast<DWORD>(std::min<size_t>(left, 1u << 20));
    DWORD written = 0;
    if (!WriteFile(h, p, chunk, &written, nullptr) || written == 0) return false;
    p += written;
    left -= written;
  }
  return true;
}

bool WriteWavHeader(HANDLE h, uint32_t data_bytes) {
  uint8_t hdr[44] = {};
  const uint32_t riff_size = 36u + data_bytes;
  const uint32_t fmt_size = 16u;
  const uint16_t audio_fmt = 1u;
  const uint16_t channels = 2u;
  const uint32_t sample_rate = 48000u;
  const uint32_t byte_rate = sample_rate * channels * 2u;
  const uint16_t block_align = channels * 2u;
  const uint16_t bits_per_sample = 16u;
  std::memcpy(hdr + 0, "RIFF", 4);
  std::memcpy(hdr + 4, &riff_size, 4);
  std::memcpy(hdr + 8, "WAVE", 4);
  std::memcpy(hdr + 12, "fmt ", 4);
  std::memcpy(hdr + 16, &fmt_size, 4);
  std::memcpy(hdr + 20, &audio_fmt, 2);
  std::memcpy(hdr + 22, &channels, 2);
  std::memcpy(hdr + 24, &sample_rate, 4);
  std::memcpy(hdr + 28, &byte_rate, 4);
  std::memcpy(hdr + 32, &block_align, 2);
  std::memcpy(hdr + 34, &bits_per_sample, 2);
  std::memcpy(hdr + 36, "data", 4);
  std::memcpy(hdr + 40, &data_bytes, 4);
  LARGE_INTEGER zero = {};
  if (!SetFilePointerEx(h, zero, nullptr, FILE_BEGIN)) return false;
  return WriteAllToHandle(h, hdr, sizeof hdr);
}

bool RunFfmpegSync(const std::wstring& exe, const std::vector<std::wstring>& args, const std::wstring& log_path,
                   std::string* error) {
  SECURITY_ATTRIBUTES sa = {};
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  HANDLE nul_in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  HANDLE nul_out = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  HANDLE err_file = CreateFileW(log_path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                FILE_ATTRIBUTE_TEMPORARY, nullptr);

  STARTUPINFOW si = {};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = nul_in != INVALID_HANDLE_VALUE ? nul_in : GetStdHandle(STD_INPUT_HANDLE);
  si.hStdOutput = nul_out != INVALID_HANDLE_VALUE ? nul_out : GetStdHandle(STD_OUTPUT_HANDLE);
  si.hStdError = err_file != INVALID_HANDLE_VALUE ? err_file : si.hStdOutput;

  std::wstring cmd = BuildCmdLine(exe, args);
  PROCESS_INFORMATION pi = {};
  const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
  if (nul_in != INVALID_HANDLE_VALUE) CloseHandle(nul_in);
  if (nul_out != INVALID_HANDLE_VALUE) CloseHandle(nul_out);
  if (err_file != INVALID_HANDLE_VALUE) CloseHandle(err_file);
  if (!ok) {
    if (error) *error = "FFmpeg could not be started";
    DeleteFileW(log_path.c_str());
    return false;
  }
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (code != 0) {
    const std::string tail = ReadLogTail(log_path);
    if (error) *error = tail.empty() ? "FFmpeg failed with exit code " + std::to_string(code) : "FFmpeg: " + tail;
    DeleteFileW(log_path.c_str());
    return false;
  }
  DeleteFileW(log_path.c_str());
  return true;
}

bool RunProcessCaptureStdout(const std::wstring& exe, const std::vector<std::wstring>& args, std::vector<uint8_t>* out,
                             std::string* error) {
  SECURITY_ATTRIBUTES sa = {};
  sa.nLength = sizeof sa;
  sa.bInheritHandle = TRUE;
  HANDLE out_read = nullptr, out_write = nullptr;
  if (!CreatePipe(&out_read, &out_write, &sa, 0)) {
    if (error) *error = "could not create output pipe";
    return false;
  }
  SetHandleInformation(out_read, HANDLE_FLAG_INHERIT, 0);
  HANDLE nul_in = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
  HANDLE nul_err = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);

  STARTUPINFOW si = {};
  si.cb = sizeof si;
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdInput = nul_in != INVALID_HANDLE_VALUE ? nul_in : GetStdHandle(STD_INPUT_HANDLE);
  si.hStdOutput = out_write;
  si.hStdError = nul_err != INVALID_HANDLE_VALUE ? nul_err : out_write;

  std::wstring cmd = BuildCmdLine(exe, args);
  PROCESS_INFORMATION pi = {};
  const BOOL ok = CreateProcessW(exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
  CloseHandle(out_write);
  if (nul_in != INVALID_HANDLE_VALUE) CloseHandle(nul_in);
  if (nul_err != INVALID_HANDLE_VALUE) CloseHandle(nul_err);
  if (!ok) {
    CloseHandle(out_read);
    if (error) *error = "could not launch FFmpeg/FFprobe";
    return false;
  }
  out->clear();
  uint8_t buf[16384];
  DWORD got = 0;
  while (ReadFile(out_read, buf, sizeof buf, &got, nullptr) && got > 0) {
    out->insert(out->end(), buf, buf + got);
  }
  CloseHandle(out_read);
  WaitForSingleObject(pi.hProcess, INFINITE);
  DWORD code = 1;
  GetExitCodeProcess(pi.hProcess, &code);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  if (code != 0) {
    if (error) *error = "FFmpeg/FFprobe failed to read the file";
    return false;
  }
  return true;
}

std::wstring GifPaletteUseFilter(int dither) {
  switch (dither) {
    case 1: return L"[0:v][1:v]paletteuse=dither=floyd_steinberg:diff_mode=rectangle";
    case 2: return L"[0:v][1:v]paletteuse=dither=bayer:bayer_scale=3:diff_mode=rectangle";
    case 3: return L"[0:v][1:v]paletteuse=dither=none:diff_mode=rectangle";
    default: return L"[0:v][1:v]paletteuse=dither=sierra2_4a:diff_mode=rectangle";
  }
}

void NarrowRgb16To8(const uint16_t* src, size_t values, std::vector<uint8_t>* out) {
  out->resize(values);
  uint8_t* dst = out->data();
  // Bit-exact for all 65,536 uint16 values with ((v * 255 + 32767) / 65535), without integer division.
  for (size_t i = 0; i < values; ++i) {
    const uint32_t t = static_cast<uint32_t>(src[i]) * 255u + 32767u;
    dst[i] = static_cast<uint8_t>((t + 1u + (t >> 16)) >> 16);
  }
}

}  // namespace

std::wstring FindFfmpegExecutable() { return FindToolExecutable(L"ffmpeg.exe"); }

void RgbToNv12(const uint8_t* rgb, uint32_t width, uint32_t height, std::vector<uint8_t>* out) {
  const size_t luma = static_cast<size_t>(width) * height;
  out->resize(luma + luma / 2);
  RgbToNv12Into(rgb, width, height, width, out->data(), out->data() + luma);
}

uint32_t VideoBitrate(uint32_t width, uint32_t height, uint32_t fps, int quality) {
  // Bits for a pixel of a frame: what keeps film grain and fine ground from smearing at 1.
  const double per_pixel = quality == 0 ? 0.08 : quality == 2 ? 0.32 : 0.17;
  const double bits = static_cast<double>(width) * height * std::max<uint32_t>(1, fps) * per_pixel;
  return static_cast<uint32_t>(std::max(400000.0, std::min(bits, 120.0e6)));
}

namespace {

constexpr size_t kMaxQueuedFrames = 3;
constexpr size_t kMaxQueuedAudio = 16;

void SetError(std::string* error, const std::string& message) {
  if (error) *error = message;
}

struct QueuedItem {
  enum class Kind : uint8_t { Video, Audio };
  Kind kind = Kind::Video;
  bool deep16 = false;
  std::vector<uint8_t> rgb;
  std::vector<int16_t> pcm;
  uint32_t audio_frames = 0;
};

}  // namespace

struct VideoWriter::Impl {
  // Worker-thread-only Media Foundation state (never accessed from the caller thread once worker is running).
  IMFSinkWriter* writer = nullptr;
  DWORD stream = 0;
  DWORD audio_stream = 0;
  uint64_t encoded_frames = 0;
  uint64_t audio_frames = 0;
  std::vector<IMFMediaBuffer*> buffer_pool;

  // Worker-thread-only FFmpeg streaming state (ProRes 422 HQ, VP9/WebM, GIF, and H.265 fallback).
  bool using_ffmpeg = false;
  std::wstring ffmpeg_exe;
  HANDLE ff_proc = nullptr;
  HANDLE ff_stdin = nullptr;
  HANDLE ff_audio_file = INVALID_HANDLE_VALUE;
  uint64_t ff_audio_bytes = 0;
  std::wstring ff_video_tmp;
  std::wstring ff_audio_tmp;
  std::wstring ff_palette_tmp;
  std::wstring ff_log_tmp;
  std::vector<uint8_t> narrow_scratch;

  // Immutable for the duration of an open file (written before worker starts, read by both threads).
  uint32_t width = 0;
  uint32_t height = 0;
  uint32_t fps = 0;
  std::wstring path;
  VideoOptions options;

  // Caller-thread / shared synchronization state.
  std::atomic<bool> open{false};
  std::atomic<bool> hardware{false};
  uint64_t submitted_frames = 0;   // caller thread only

  std::mutex mutex;
  std::condition_variable cv_open;
  std::condition_variable cv_work;
  std::condition_variable cv_space;
  std::condition_variable cv_done;
  std::thread worker;

  bool open_done = false;
  bool open_ok = false;
  std::string open_error;

  std::deque<QueuedItem> queue;
  size_t queued_video = 0;
  size_t queued_audio = 0;
  std::vector<std::vector<uint8_t>> free_video;
  std::vector<std::vector<int16_t>> free_audio;

  uint64_t completed_video = 0;
  bool closing = false;
  bool aborting = false;
  bool worker_failed = false;
  std::string worker_error;
  bool close_failed = false;
  std::string close_error;

  void ReleaseBuffers() {
    for (IMFMediaBuffer* buf : buffer_pool) {
      if (buf) buf->Release();
    }
    buffer_pool.clear();
  }

  void CleanupFfmpeg(bool terminate_proc) {
    if (ff_stdin) {
      CloseHandle(ff_stdin);
      ff_stdin = nullptr;
    }
    if (ff_proc) {
      if (terminate_proc) {
        TerminateProcess(ff_proc, 1);
        WaitForSingleObject(ff_proc, 3000);
      }
      CloseHandle(ff_proc);
      ff_proc = nullptr;
    }
    if (ff_audio_file != INVALID_HANDLE_VALUE) {
      CloseHandle(ff_audio_file);
      ff_audio_file = INVALID_HANDLE_VALUE;
    }
    if (!ff_video_tmp.empty()) { DeleteFileW(ff_video_tmp.c_str()); ff_video_tmp.clear(); }
    if (!ff_audio_tmp.empty()) { DeleteFileW(ff_audio_tmp.c_str()); ff_audio_tmp.clear(); }
    if (!ff_palette_tmp.empty()) { DeleteFileW(ff_palette_tmp.c_str()); ff_palette_tmp.clear(); }
    if (!ff_log_tmp.empty()) { DeleteFileW(ff_log_tmp.c_str()); ff_log_tmp.clear(); }
    using_ffmpeg = false;
    ff_audio_bytes = 0;
  }

  bool OpenFfmpegWriter(const VideoOptions& opts, std::string* error) {
    CleanupFfmpeg(true);
    ffmpeg_exe = FindFfmpegExecutable();
    if (ffmpeg_exe.empty()) {
      SetError(error, "FFmpeg is required for this export format (place ffmpeg.exe next to Director or on PATH)");
      return false;
    }
    const bool wants_audio = opts.audio && opts.codec != VideoCodec::Gif;
    const bool two_pass_gif = opts.codec == VideoCodec::Gif;
    ff_log_tmp = path + L".ffmpeg.log";

    std::wstring video_target = path;
    if (two_pass_gif) {
      ff_video_tmp = path + L".gifsrc.tmp.mkv";
      ff_palette_tmp = path + L".palette.tmp.png";
      video_target = ff_video_tmp;
    } else if (wants_audio) {
      const wchar_t* ext = opts.codec == VideoCodec::ProRes422HQ ? L".mov"
                           : opts.codec == VideoCodec::Vp9       ? L".webm"
                                                                 : L".mp4";
      ff_video_tmp = path + L".video.tmp" + ext;
      ff_audio_tmp = path + L".audio.tmp.wav";
      video_target = ff_video_tmp;
      ff_audio_file = CreateFileW(ff_audio_tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_TEMPORARY, nullptr);
      if (ff_audio_file == INVALID_HANDLE_VALUE || !WriteWavHeader(ff_audio_file, 0)) {
        CleanupFfmpeg(true);
        SetError(error, "the temporary audio file could not be created");
        return false;
      }
      ff_audio_bytes = 0;
    }

    const std::wstring size_arg = std::to_wstring(width) + L"x" + std::to_wstring(height);
    const std::wstring fps_arg = std::to_wstring(fps);
    const std::wstring pix_in = opts.deep_16bit ? L"rgb48le" : L"rgb24";
    const int q = std::clamp(opts.quality, 0, 2);

    std::vector<std::wstring> args = {
        L"-y", L"-hide_banner", L"-loglevel", L"error",
        L"-f", L"rawvideo", L"-pix_fmt", pix_in, L"-s", size_arg, L"-r", fps_arg, L"-i", L"pipe:0",
    };

    if (opts.codec == VideoCodec::H265) {
      const wchar_t* crf = q == 0 ? L"26" : q == 2 ? L"15" : L"20";
      const wchar_t* preset = q == 0 ? L"fast" : q == 2 ? L"slow" : L"medium";
      args.insert(args.end(), {L"-c:v", L"libx265", L"-preset", preset, L"-crf", crf, L"-tag:v", L"hvc1",
                               L"-pix_fmt", L"yuv420p"});
      if (!wants_audio) args.insert(args.end(), {L"-movflags", L"+faststart"});
      args.insert(args.end(), {L"-f", L"mp4", video_target});
    } else if (opts.codec == VideoCodec::ProRes422HQ) {
      const wchar_t* bits_per_mb = q == 0 ? L"600" : q == 2 ? L"1000" : L"800";
      args.insert(args.end(), {L"-c:v", L"prores_ks", L"-profile:v", L"3", L"-vendor", L"apl0",
                               L"-bits_per_mb", bits_per_mb, L"-pix_fmt", L"yuv422p10le",
                               L"-color_primaries", L"bt709", L"-color_trc", L"bt709", L"-colorspace", L"bt709",
                               L"-f", L"mov", video_target});
    } else if (opts.codec == VideoCodec::Vp9) {
      const wchar_t* crf = q == 0 ? L"34" : q == 2 ? L"18" : L"26";
      const wchar_t* cpu = q == 0 ? L"4" : q == 2 ? L"1" : L"2";
      args.insert(args.end(), {L"-c:v", L"libvpx-vp9", L"-b:v", L"0", L"-crf", crf, L"-deadline", L"good",
                               L"-cpu-used", cpu, L"-row-mt", L"1", L"-pix_fmt", L"yuv420p",
                               L"-f", L"webm", video_target});
    } else if (opts.codec == VideoCodec::Gif) {
      args.insert(args.end(), {L"-c:v", L"utvideo", L"-pix_fmt", L"rgb24", L"-f", L"matroska", video_target});
    } else {
      CleanupFfmpeg(true);
      SetError(error, "unsupported FFmpeg codec");
      return false;
    }

    SECURITY_ATTRIBUTES sa = {};
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    HANDLE in_read = nullptr, in_write = nullptr;
    if (!CreatePipe(&in_read, &in_write, &sa, 1 << 20)) {
      CleanupFfmpeg(true);
      SetError(error, "could not create FFmpeg input pipe");
      return false;
    }
    SetHandleInformation(in_write, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul_out = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    HANDLE err_file = CreateFileW(ff_log_tmp.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, CREATE_ALWAYS,
                                  FILE_ATTRIBUTE_TEMPORARY, nullptr);

    STARTUPINFOW si = {};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = in_read;
    si.hStdOutput = nul_out != INVALID_HANDLE_VALUE ? nul_out : GetStdHandle(STD_OUTPUT_HANDLE);
    si.hStdError = err_file != INVALID_HANDLE_VALUE ? err_file : si.hStdOutput;

    std::wstring cmd = BuildCmdLine(ffmpeg_exe, args);
    PROCESS_INFORMATION pi = {};
    const BOOL ok = CreateProcessW(ffmpeg_exe.c_str(), cmd.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    CloseHandle(in_read);
    if (nul_out != INVALID_HANDLE_VALUE) CloseHandle(nul_out);
    if (err_file != INVALID_HANDLE_VALUE) CloseHandle(err_file);
    if (!ok) {
      CloseHandle(in_write);
      CleanupFfmpeg(true);
      SetError(error, "FFmpeg could not be started");
      return false;
    }
    CloseHandle(pi.hThread);
    ff_proc = pi.hProcess;
    ff_stdin = in_write;
    using_ffmpeg = true;
    encoded_frames = 0;
    audio_frames = 0;
    hardware.store(false, std::memory_order_release);
    if (error) error->clear();
    return true;
  }

  bool EncodeVideoFfmpeg(const uint8_t* data, size_t bytes, bool is_deep16, std::string* error) {
    if (!ff_stdin || !data) {
      SetError(error, "no FFmpeg export is open");
      return false;
    }
    const uint8_t* send_ptr = data;
    size_t send_bytes = bytes;
    if (is_deep16 && !options.deep_16bit) {
      NarrowRgb16To8(reinterpret_cast<const uint16_t*>(data), bytes / 2, &narrow_scratch);
      send_ptr = narrow_scratch.data();
      send_bytes = narrow_scratch.size();
    }
    if (!WriteAllToHandle(ff_stdin, send_ptr, send_bytes)) {
      const std::string tail = ReadLogTail(ff_log_tmp);
      SetError(error, tail.empty() ? "FFmpeg stopped accepting video frames" : "FFmpeg: " + tail);
      return false;
    }
    ++encoded_frames;
    return true;
  }

  bool EncodeAudioFfmpeg(const int16_t* pcm, uint32_t frames, std::string* error) {
    if (options.codec == VideoCodec::Gif) return true;
    if (ff_audio_file == INVALID_HANDLE_VALUE || !pcm || !frames) return false;
    const size_t bytes = static_cast<size_t>(frames) * 4u;
    if (!WriteAllToHandle(ff_audio_file, pcm, bytes)) {
      SetError(error, "temporary audio could not be written");
      return false;
    }
    ff_audio_bytes += bytes;
    audio_frames += frames;
    return true;
  }

  bool CloseFfmpegWriter(std::string* error) {
    if (ff_stdin) {
      CloseHandle(ff_stdin);
      ff_stdin = nullptr;
    }
    DWORD exit_code = 1;
    if (ff_proc) {
      WaitForSingleObject(ff_proc, INFINITE);
      GetExitCodeProcess(ff_proc, &exit_code);
      CloseHandle(ff_proc);
      ff_proc = nullptr;
    }
    if (exit_code != 0 || encoded_frames == 0) {
      const std::string tail = ReadLogTail(ff_log_tmp);
      CleanupFfmpeg(false);
      DeleteFileW(path.c_str());
      SetError(error, encoded_frames == 0 ? "the video has no frames"
                                          : (tail.empty() ? "FFmpeg could not finish the file" : "FFmpeg: " + tail));
      return false;
    }
    if (!ff_log_tmp.empty()) DeleteFileW(ff_log_tmp.c_str());

    // Two-pass palettegen + paletteuse for animated GIF.
    if (options.codec == VideoCodec::Gif) {
      const std::wstring pass_log = path + L".gifpass.log";
      std::vector<std::wstring> pass1 = {
          L"-y", L"-hide_banner", L"-loglevel", L"error",
          L"-i", ff_video_tmp,
          L"-vf", L"palettegen=max_colors=256:stats_mode=diff",
          ff_palette_tmp,
      };
      if (!RunFfmpegSync(ffmpeg_exe, pass1, pass_log, error)) {
        CleanupFfmpeg(false);
        DeleteFileW(path.c_str());
        return false;
      }
      std::vector<std::wstring> pass2 = {
          L"-y", L"-hide_banner", L"-loglevel", L"error",
          L"-i", ff_video_tmp, L"-i", ff_palette_tmp,
          L"-lavfi", GifPaletteUseFilter(options.gif_dither),
          L"-loop", L"0", path,
      };
      const bool ok = RunFfmpegSync(ffmpeg_exe, pass2, pass_log, error);
      CleanupFfmpeg(false);
      if (!ok) DeleteFileW(path.c_str());
      return ok;
    }

    // Mux synchronized audio if audio was enabled.
    if (ff_audio_file != INVALID_HANDLE_VALUE) {
      const uint32_t data_bytes = static_cast<uint32_t>(std::min<uint64_t>(ff_audio_bytes, 0xFFFFFF00ull));
      const bool patched = WriteWavHeader(ff_audio_file, data_bytes);
      CloseHandle(ff_audio_file);
      ff_audio_file = INVALID_HANDLE_VALUE;
      if (!patched) {
        CleanupFfmpeg(false);
        SetError(error, "the temporary audio file could not be finalized");
        return false;
      }
      if (audio_frames > 0) {
        std::vector<std::wstring> mux = {
            L"-y", L"-hide_banner", L"-loglevel", L"error",
            L"-i", ff_video_tmp, L"-i", ff_audio_tmp,
            L"-map", L"0:v:0", L"-map", L"1:a:0", L"-c:v", L"copy",
        };
        if (options.codec == VideoCodec::ProRes422HQ) {
          mux.insert(mux.end(), {L"-c:a", L"pcm_s16le", L"-shortest", L"-f", L"mov", path});
        } else if (options.codec == VideoCodec::Vp9) {
          mux.insert(mux.end(), {L"-c:a", L"libopus", L"-b:a", L"192k", L"-shortest", L"-f", L"webm", path});
        } else {
          mux.insert(mux.end(), {L"-c:a", L"aac", L"-b:a", L"192k", L"-movflags", L"+faststart", L"-shortest", L"-f", L"mp4", path});
        }
        const bool ok = RunFfmpegSync(ffmpeg_exe, mux, path + L".mux.log", error);
        CleanupFfmpeg(false);
        if (!ok) DeleteFileW(path.c_str());
        return ok;
      }
      // Audio was requested but 0 audio samples were written: move video-only temp into place.
      const BOOL moved = MoveFileExW(ff_video_tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
      ff_video_tmp.clear();
      CleanupFfmpeg(false);
      if (!moved) {
        SetError(error, "the finished video file could not be moved into place");
        return false;
      }
      return true;
    }

    CleanupFfmpeg(false);
    return true;
  }

  bool OpenSinkWriter(const VideoOptions& opts, std::string* error) {
    const bool hevc = opts.codec == VideoCodec::H265;
    const uint32_t base_bits = opts.bits_per_second ? opts.bits_per_second : VideoBitrate(width, height, fps, opts.quality);
    const uint32_t bits = hevc ? std::max<uint32_t>(350000u, static_cast<uint32_t>(static_cast<uint64_t>(base_bits) * 7u / 10u))
                               : base_bits;
    IMFSinkWriter* created = nullptr;
    bool hw = false;
    for (const bool try_hardware : {true, false}) {
      if (try_hardware && (!opts.hardware || (!hevc && g_card_gave_up.load() && opts.card_fails_at < 0))) continue;
      IMFAttributes* attributes = nullptr;
      IMFAttributes* encoding = nullptr;
      IMFMediaType* out = nullptr;
      IMFMediaType* in = nullptr;
      HRESULT hr = MFCreateAttributes(&attributes, 2);
      if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, try_hardware ? TRUE : FALSE);
      if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE);
      if (SUCCEEDED(hr)) hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attributes, &created);
      if (FAILED(hr)) {
        Release(attributes);
        SetError(error, Failure("the file could not be made", hr));
        created = nullptr;
        continue;
      }
      const GUID out_subtype = hevc ? kMfVideoFormatHevc : MFVideoFormat_H264;
      bool ok = VideoType(out_subtype, width, height, fps, &out) && VideoType(MFVideoFormat_NV12, width, height, fps, &in);
      if (ok) {
        out->SetUINT32(MF_MT_AVG_BITRATE, bits);
        out->SetUINT32(MF_MT_MPEG2_PROFILE, hevc ? kHevcProfileMain : eAVEncH264VProfile_High);
        hr = created->AddStream(out, &stream);
        if (SUCCEEDED(hr) && opts.keyframe_every && SUCCEEDED(MFCreateAttributes(&encoding, 1))) {
          encoding->SetUINT32(CODECAPI_AVEncMPVGOPSize, opts.keyframe_every);
        }
        if (SUCCEEDED(hr)) hr = created->SetInputMediaType(stream, in, encoding);
        if (SUCCEEDED(hr) && opts.audio) {
          audio_frames = 0;
          for (bool encoded : {true, false}) {
            IMFMediaType* type = nullptr;
            hr = MFCreateMediaType(&type);
            if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio);
            if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, encoded ? MFAudioFormat_AAC : MFAudioFormat_PCM);
            if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
            if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_NUM_CHANNELS, 2);
            if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_SAMPLES_PER_SECOND, 48000);
            if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AUDIO_AVG_BYTES_PER_SECOND, encoded ? 24000 : 192000);
            if (SUCCEEDED(hr) && !encoded) hr = type->SetUINT32(MF_MT_AUDIO_BLOCK_ALIGNMENT, 4);
            if (SUCCEEDED(hr)) hr = encoded ? created->AddStream(type, &audio_stream)
                                            : created->SetInputMediaType(audio_stream, type, nullptr);
            Release(type);
            if (FAILED(hr)) break;
          }
        }
        if (SUCCEEDED(hr)) hr = created->BeginWriting();
        ok = SUCCEEDED(hr);
        if (!ok) SetError(error, Failure(hevc ? "Windows has no H.265/HEVC encoder for this picture"
                                              : "Windows has no H.264 encoder for this picture", hr));
      } else {
        SetError(error, "the video's format could not be described");
      }
      Release(out);
      Release(in);
      Release(encoding);
      Release(attributes);
      if (ok) {
        hw = try_hardware;
        break;
      }
      Release(created);
      DeleteFileW(path.c_str());
    }
    if (!created) return false;
    if (error) error->clear();
    writer = created;
    encoded_frames = 0;
    audio_frames = 0;
    hardware.store(hw, std::memory_order_release);
    return true;
  }

  bool EncodeVideo(const uint8_t* rgb, std::string* error) {
    if (!writer || !rgb) {
      SetError(error, "no video is being written");
      return false;
    }
    const size_t luma = static_cast<size_t>(width) * height;
    const DWORD size = static_cast<DWORD>(luma + luma / 2);
    for (int attempt = 0; attempt < 2; ++attempt) {
      IMFMediaBuffer* buffer = nullptr;
      IMFSample* sample = nullptr;
      bool at_the_encoder = false;
      HRESULT hr = S_OK;
      // Reuse a pooled buffer only when no async encoder holds an extra reference to it (refcount == 1).
      for (IMFMediaBuffer* candidate : buffer_pool) {
        candidate->AddRef();
        if (candidate->Release() == 1) {
          DWORD max_len = 0;
          if (SUCCEEDED(candidate->GetMaxLength(&max_len)) && max_len >= size) {
            buffer = candidate;
            buffer->AddRef();
            break;
          }
        }
      }
      if (!buffer) {
        hr = MFCreateMemoryBuffer(size, &buffer);
        if (SUCCEEDED(hr) && buffer_pool.size() < 4) {
          buffer->AddRef();
          buffer_pool.push_back(buffer);
        }
      }
      if (SUCCEEDED(hr)) {
        BYTE* bytes = nullptr;
        hr = buffer->Lock(&bytes, nullptr, nullptr);
        if (SUCCEEDED(hr)) {
          RgbToNv12Into(rgb, width, height, width, bytes, bytes + luma);
          buffer->Unlock();
          hr = buffer->SetCurrentLength(size);
        }
      }
      if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
      if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer);
      const bool hw = hardware.load(std::memory_order_acquire);
      if (SUCCEEDED(hr)) {
        // In units of 100 ns, from the frame's number: no error adds up over a long film.
        const LONGLONG start = static_cast<LONGLONG>(encoded_frames * 10000000ull / fps);
        const LONGLONG next = static_cast<LONGLONG>((encoded_frames + 1) * 10000000ull / fps);
        sample->SetSampleTime(start);
        sample->SetSampleDuration(next - start);
        at_the_encoder = true;
        const bool gives_up = hw && options.card_fails_at >= 0 && encoded_frames == static_cast<uint64_t>(options.card_fails_at);
        hr = gives_up ? E_FAIL : writer->WriteSample(stream, sample);
      }
      Release(sample);
      Release(buffer);
      if (FAILED(hr) && at_the_encoder && hw && !DiskFull(hr)) {
        if (options.codec != VideoCodec::H265) g_card_gave_up.store(true);
        if (encoded_frames > 0 || attempt > 0) {
          SetError(error, Failure("the graphics card's encoder gave up", hr) + "; exported again, the processor does it");
          return false;
        }
        // Nothing is in the file yet: start it again with the processor's encoder, and retry frame 0.
        Release(writer);
        ReleaseBuffers();
        DeleteFileW(path.c_str());
        VideoOptions sw_options = options;
        sw_options.hardware = false;
        if (!OpenSinkWriter(sw_options, error)) {
          if (options.codec == VideoCodec::H265 && OpenFfmpegWriter(sw_options, error)) {
            options = sw_options;
            return EncodeVideoFfmpeg(rgb, static_cast<size_t>(width) * height * 3u, false, error);
          }
          return false;
        }
        options = sw_options;
        continue;
      }
      if (FAILED(hr)) {
        SetError(error, Failure("a frame could not be encoded", hr));
        return false;
      }
      ++encoded_frames;
      return true;
    }
    return false;
  }

  bool EncodeAudio(const int16_t* pcm, uint32_t frames, std::string* error) {
    if (!writer || !pcm || !frames) return false;
    IMFMediaBuffer* buffer = nullptr;
    IMFSample* sample = nullptr;
    const DWORD size = frames * 4;
    HRESULT hr = MFCreateMemoryBuffer(size, &buffer);
    if (SUCCEEDED(hr)) {
      BYTE* bytes = nullptr;
      hr = buffer->Lock(&bytes, nullptr, nullptr);
      if (SUCCEEDED(hr)) {
        std::memcpy(bytes, pcm, size);
        buffer->Unlock();
        hr = buffer->SetCurrentLength(size);
      }
    }
    if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer);
    if (SUCCEEDED(hr)) {
      const LONGLONG start = static_cast<LONGLONG>(audio_frames * 10000000ull / 48000);
      const LONGLONG next = static_cast<LONGLONG>((audio_frames + frames) * 10000000ull / 48000);
      sample->SetSampleTime(start);
      sample->SetSampleDuration(next - start);
      hr = writer->WriteSample(audio_stream, sample);
    }
    Release(sample);
    Release(buffer);
    if (FAILED(hr)) {
      SetError(error, Failure("audio could not be encoded", hr));
      return false;
    }
    audio_frames += frames;
    return true;
  }

  void WorkerMain() {
    const bool wants_mf = options.codec == VideoCodec::H264 ||
                          (options.codec == VideoCodec::H265 && options.prefer_mf_hevc && MediaFoundationThere());
    Session session;
    std::string err;
    bool opened = false;
    if (options.codec == VideoCodec::H264) {
      if (!session.ok()) err = Session::Problem();
      else opened = OpenSinkWriter(options, &err);
    } else if (options.codec == VideoCodec::H265) {
      if (wants_mf && session.ok()) opened = OpenSinkWriter(options, &err);
      if (!opened) {
        std::string ff_err;
        if (OpenFfmpegWriter(options, &ff_err)) {
          opened = true;
          err.clear();
        } else if (err.empty()) {
          err = ff_err;
        } else {
          err += "; FFmpeg fallback: " + ff_err;
        }
      }
    } else {
      opened = OpenFfmpegWriter(options, &err);
    }
    {
      std::lock_guard<std::mutex> lock(mutex);
      open_ok = opened;
      open_error = std::move(err);
      open_done = true;
    }
    cv_open.notify_one();
    if (!opened) return;

    bool local_failed = false;
    for (;;) {
      QueuedItem item;
      bool has_item = false;
      bool do_abort = false;
      bool do_close = false;
      {
        std::unique_lock<std::mutex> lock(mutex);
        cv_work.wait(lock, [&] { return aborting || !queue.empty() || closing; });
        if (aborting) {
          do_abort = true;
        } else if (!queue.empty()) {
          item = std::move(queue.front());
          queue.pop_front();
          if (item.kind == QueuedItem::Kind::Video) --queued_video;
          else --queued_audio;
          has_item = true;
        } else if (closing) {
          do_close = true;
        }
      }
      if (do_abort) break;
      if (has_item) {
        cv_space.notify_one();
        if (!local_failed) {
          std::string step_err;
          bool ok = false;
          if (using_ffmpeg) {
            ok = item.kind == QueuedItem::Kind::Video
                     ? EncodeVideoFfmpeg(item.rgb.data(), item.rgb.size(), item.deep16, &step_err)
                     : EncodeAudioFfmpeg(item.pcm.data(), item.audio_frames, &step_err);
          } else if (item.kind == QueuedItem::Kind::Video) {
            if (item.deep16) {
              NarrowRgb16To8(reinterpret_cast<const uint16_t*>(item.rgb.data()), item.rgb.size() / 2, &narrow_scratch);
              ok = EncodeVideo(narrow_scratch.data(), &step_err);
            } else {
              ok = EncodeVideo(item.rgb.data(), &step_err);
            }
          } else {
            ok = EncodeAudio(item.pcm.data(), item.audio_frames, &step_err);
          }
          if (!ok) {
            local_failed = true;
            std::lock_guard<std::mutex> lock(mutex);
            if (!worker_failed) {
              worker_failed = true;
              worker_error = std::move(step_err);
            }
            cv_space.notify_all();
            cv_done.notify_all();
          } else if (item.kind == QueuedItem::Kind::Video) {
            std::lock_guard<std::mutex> lock(mutex);
            completed_video = encoded_frames;
            cv_done.notify_all();
          }
        }
        {
          std::lock_guard<std::mutex> lock(mutex);
          if (item.kind == QueuedItem::Kind::Video) {
            if (free_video.size() < kMaxQueuedFrames + 1) free_video.push_back(std::move(item.rgb));
          } else {
            if (free_audio.size() < kMaxQueuedAudio) free_audio.push_back(std::move(item.pcm));
          }
        }
        continue;
      }
      if (do_close) {
        if (local_failed) break;
        if (using_ffmpeg) {
          std::string fin_err;
          if (!CloseFfmpegWriter(&fin_err)) {
            std::lock_guard<std::mutex> lock(mutex);
            close_failed = true;
            close_error = std::move(fin_err);
          }
          break;
        }
        HRESULT hr = writer ? writer->Finalize() : E_FAIL;
        Release(writer);
        ReleaseBuffers();
        const bool hw = hardware.load(std::memory_order_acquire);
        if (hw && options.card_fails_at >= 0 && encoded_frames == static_cast<uint64_t>(options.card_fails_at)) {
          hr = E_FAIL;
        }
        if (FAILED(hr)) {
          std::string fin_err = Failure("the file could not be finished", hr);
          if (hw && encoded_frames > 0 && !DiskFull(hr)) {
            if (options.codec != VideoCodec::H265) g_card_gave_up.store(true);
            fin_err += "; exported again, the processor does it";
          }
          std::lock_guard<std::mutex> lock(mutex);
          close_failed = true;
          close_error = std::move(fin_err);
        }
        break;
      }
    }
    if (using_ffmpeg) CleanupFfmpeg(true);
    Release(writer);
    ReleaseBuffers();
  }

  void StopWorker(bool abort) {
    if (worker.joinable()) {
      {
        std::lock_guard<std::mutex> lock(mutex);
        if (abort) aborting = true;
        else closing = true;
      }
      cv_work.notify_one();
      worker.join();
    }
    open.store(false, std::memory_order_release);
    hardware.store(false, std::memory_order_release);
    queue.clear();
    queued_video = 0;
    queued_audio = 0;
    free_video.clear();
    free_audio.clear();
  }
};

VideoWriter::VideoWriter() : impl_(new Impl) {}

VideoWriter::~VideoWriter() {
  impl_->StopWorker(true);
  delete impl_;
}

uint32_t VideoWriter::width() const { return impl_->width; }
uint32_t VideoWriter::height() const { return impl_->height; }
uint64_t VideoWriter::frames() const { return impl_->submitted_frames; }

bool VideoWriter::hardware() const {
  return impl_->open.load(std::memory_order_acquire) && impl_->hardware.load(std::memory_order_acquire);
}

bool VideoWriter::Open(const std::wstring& path, uint32_t width, uint32_t height, uint32_t fps, uint32_t bits_per_second,
                       std::string* error) {
  VideoOptions options;
  options.bits_per_second = bits_per_second;
  options.hardware = false;
  return Open(path, width, height, fps, options, error);
}

bool VideoWriter::Open(const std::wstring& path, uint32_t width, uint32_t height, uint32_t fps, const VideoOptions& options,
                       std::string* error) {
  Impl& s = *impl_;
  if (s.open.load(std::memory_order_acquire)) {
    SetError(error, "a video is being written already");
    return false;
  }
  const bool needs_even = options.codec != VideoCodec::Gif;
  const uint32_t w = needs_even ? (width & ~1u) : width;
  const uint32_t h = needs_even ? (height & ~1u) : height;
  if (w < 16 || h < 16 || fps < 1 || fps > 240) {
    SetError(error, "not a size or a rate a video can have");
    return false;
  }
  if (options.codec == VideoCodec::H264 && !MediaFoundationThere()) {
    SetError(error, Session::Problem());
    return false;
  }
  // Reset state cleanly for a new file (supports reusing the same VideoWriter instance after Close).
  s.StopWorker(true);
  s.width = w;
  s.height = h;
  s.fps = fps;
  s.path = path;
  s.options = options;
  s.submitted_frames = 0;
  s.open_done = false;
  s.open_ok = false;
  s.open_error.clear();
  s.completed_video = 0;
  s.closing = false;
  s.aborting = false;
  s.worker_failed = false;
  s.worker_error.clear();
  s.close_failed = false;
  s.close_error.clear();

  s.worker = std::thread([&s] { s.WorkerMain(); });
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    s.cv_open.wait(lock, [&] { return s.open_done; });
  }
  if (!s.open_ok) {
    const std::string err = s.open_error;
    s.StopWorker(true);
    SetError(error, err);
    return false;
  }
  if (error) error->clear();
  s.open.store(true, std::memory_order_release);
  return true;
}

bool VideoWriter::Write(const uint8_t* rgb, uint32_t stride_width, std::string* error) {
  Impl& s = *impl_;
  if (!s.open.load(std::memory_order_acquire) || !rgb || stride_width < s.width) {
    SetError(error, "no video is being written");
    return false;
  }
  std::vector<uint8_t> slot;
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    s.cv_space.wait(lock, [&] { return s.queued_video < kMaxQueuedFrames || s.worker_failed; });
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    if (!s.free_video.empty()) {
      slot = std::move(s.free_video.back());
      s.free_video.pop_back();
    }
  }
  // Pack tightly to width * height * 3 bytes outside the lock so the worker overlaps freely.
  const size_t dst_row = static_cast<size_t>(s.width) * 3;
  const size_t total_bytes = dst_row * s.height;
  slot.resize(total_bytes);
  if (stride_width == s.width) {
    std::memcpy(slot.data(), rgb, total_bytes);
  } else {
    const size_t src_row = static_cast<size_t>(stride_width) * 3;
    for (uint32_t y = 0; y < s.height; ++y) {
      std::memcpy(slot.data() + static_cast<size_t>(y) * dst_row, rgb + static_cast<size_t>(y) * src_row, dst_row);
    }
  }
  const uint64_t target_frame = s.submitted_frames + 1;
  // Frame 0 on hardware waits synchronously so first-frame GPU->CPU fallback updates hardware() immediately
  // and never loses subsequent audio/video frames on file reopen; test fault injection (card_fails_at >= 0)
  // also syncs per frame so failure hits deterministically on the requested frame.
  const bool sync_frame = (target_frame == 1 && s.hardware.load(std::memory_order_acquire)) || s.options.card_fails_at >= 0;
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      if (s.free_video.size() < kMaxQueuedFrames + 1) s.free_video.push_back(std::move(slot));
      SetError(error, s.worker_error);
      return false;
    }
    QueuedItem item;
    item.kind = QueuedItem::Kind::Video;
    item.deep16 = false;
    item.rgb = std::move(slot);
    s.queue.push_back(std::move(item));
    ++s.queued_video;
    s.cv_work.notify_one();
    if (sync_frame) {
      s.cv_done.wait(lock, [&] { return s.completed_video >= target_frame || s.worker_failed; });
      if (s.worker_failed) {
        SetError(error, s.worker_error);
        return false;
      }
    }
  }
  s.submitted_frames = target_frame;
  return true;
}

bool VideoWriter::Write16(const uint16_t* rgb16, uint32_t stride_width, std::string* error) {
  Impl& s = *impl_;
  if (!s.open.load(std::memory_order_acquire) || !rgb16 || stride_width < s.width) {
    SetError(error, "no video is being written");
    return false;
  }
  std::vector<uint8_t> slot;
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    s.cv_space.wait(lock, [&] { return s.queued_video < kMaxQueuedFrames || s.worker_failed; });
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    if (!s.free_video.empty()) {
      slot = std::move(s.free_video.back());
      s.free_video.pop_back();
    }
  }
  const size_t dst_row = static_cast<size_t>(s.width) * 6u;
  const size_t total_bytes = dst_row * s.height;
  slot.resize(total_bytes);
  if (stride_width == s.width) {
    std::memcpy(slot.data(), rgb16, total_bytes);
  } else {
    const size_t src_row = static_cast<size_t>(stride_width) * 3u;
    for (uint32_t y = 0; y < s.height; ++y) {
      std::memcpy(slot.data() + static_cast<size_t>(y) * dst_row, rgb16 + static_cast<size_t>(y) * src_row, dst_row);
    }
  }
  const uint64_t target_frame = s.submitted_frames + 1;
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      if (s.free_video.size() < kMaxQueuedFrames + 1) s.free_video.push_back(std::move(slot));
      SetError(error, s.worker_error);
      return false;
    }
    QueuedItem item;
    item.kind = QueuedItem::Kind::Video;
    item.deep16 = true;
    item.rgb = std::move(slot);
    s.queue.push_back(std::move(item));
    ++s.queued_video;
    s.cv_work.notify_one();
  }
  s.submitted_frames = target_frame;
  return true;
}

bool VideoWriter::WriteAudio(const int16_t* pcm, uint32_t frames, std::string* error) {
  Impl& s = *impl_;
  if (!s.open.load(std::memory_order_acquire) || !pcm || !frames) return false;
  std::vector<int16_t> slot;
  {
    std::unique_lock<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    s.cv_space.wait(lock, [&] { return s.queued_audio < kMaxQueuedAudio || s.worker_failed; });
    if (s.worker_failed) {
      SetError(error, s.worker_error);
      return false;
    }
    if (!s.free_audio.empty()) {
      slot = std::move(s.free_audio.back());
      s.free_audio.pop_back();
    }
  }
  const size_t samples = static_cast<size_t>(frames) * 2;
  slot.resize(samples);
  std::memcpy(slot.data(), pcm, samples * sizeof(int16_t));
  {
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.worker_failed) {
      if (s.free_audio.size() < kMaxQueuedAudio) s.free_audio.push_back(std::move(slot));
      SetError(error, s.worker_error);
      return false;
    }
    QueuedItem item;
    item.kind = QueuedItem::Kind::Audio;
    item.pcm = std::move(slot);
    item.audio_frames = frames;
    s.queue.push_back(std::move(item));
    ++s.queued_audio;
  }
  s.cv_work.notify_one();
  return true;
}

bool VideoWriter::Close(std::string* error) {
  Impl& s = *impl_;
  if (!s.open.load(std::memory_order_acquire)) {
    SetError(error, "no video is being written");
    return false;
  }
  s.StopWorker(false);
  if (s.worker_failed) {
    SetError(error, s.worker_error);
    return false;
  }
  if (s.close_failed) {
    SetError(error, s.close_error);
    return false;
  }
  return true;
}

namespace {

// Opens a file for reading compressed video samples without instantiating a decoder or RGB32 converter.
bool OpenRawReader(const std::wstring& path, IMFSourceReader** out, uint32_t* width, uint32_t* height, double* fps,
                   bool* file_opened, std::string* error) {
  *file_opened = false;
  IMFSourceReader* reader = nullptr;
  IMFMediaType* current = nullptr;
  HRESULT hr = MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader);
  if (SUCCEEDED(hr)) {
    *file_opened = true;
    hr = reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current);
  }
  if (SUCCEEDED(hr)) {
    UINT32 w = 0, h = 0, rate = 0, per = 0;
    hr = MFGetAttributeSize(current, MF_MT_FRAME_SIZE, &w, &h);
    if (SUCCEEDED(hr) && (w == 0 || h == 0)) hr = E_FAIL;
    // HEVC may store a padded coded frame. Report the visible picture.
    MFVideoArea area{};
    UINT32 size = 0;
    if (SUCCEEDED(hr) && SUCCEEDED(current->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE,
        reinterpret_cast<UINT8*>(&area), sizeof(area), &size)) && size == sizeof(area) &&
        area.Area.cx > 0 && area.Area.cy > 0 && static_cast<UINT32>(area.Area.cx) <= w &&
        static_cast<UINT32>(area.Area.cy) <= h) {
      w = static_cast<UINT32>(area.Area.cx);
      h = static_cast<UINT32>(area.Area.cy);
    }
    *width = w;
    *height = h;
    *fps = SUCCEEDED(MFGetAttributeRatio(current, MF_MT_FRAME_RATE, &rate, &per)) && per ? static_cast<double>(rate) / per : 0;
  }
  Release(current);
  if (FAILED(hr)) {
    Release(reader);
    *error = Failure("the video could not be opened", hr);
    return false;
  }
  *out = reader;
  return true;
}

// Opens a file for reading its picture as RGB32, whatever it is encoded as.
bool OpenReader(const std::wstring& path, IMFSourceReader** out, uint32_t* width, uint32_t* height, double* fps,
                std::string* error) {
  IMFAttributes* attributes = nullptr;
  IMFSourceReader* reader = nullptr;
  IMFMediaType* wanted = nullptr;
  IMFMediaType* current = nullptr;
  HRESULT hr = MFCreateAttributes(&attributes, 1);
  if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
  if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(path.c_str(), attributes, &reader);
  if (SUCCEEDED(hr)) hr = MFCreateMediaType(&wanted);
  if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
  if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
  if (SUCCEEDED(hr)) hr = reader->SetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, wanted);
  if (SUCCEEDED(hr)) hr = reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &current);
  if (SUCCEEDED(hr)) {
    UINT32 w = 0, h = 0, rate = 0, per = 0;
    hr = MFGetAttributeSize(current, MF_MT_FRAME_SIZE, &w, &h);
    *width = w;
    *height = h;
    *fps = SUCCEEDED(MFGetAttributeRatio(current, MF_MT_FRAME_RATE, &rate, &per)) && per ? static_cast<double>(rate) / per : 0;
  }
  Release(current);
  Release(wanted);
  Release(attributes);
  if (FAILED(hr)) {
    Release(reader);
    *error = Failure("the video could not be opened", hr);
    return false;
  }
  *out = reader;
  return true;
}

// The next frame, or null at the end of the file (`ended`) or on an error.
IMFSample* NextFrame(IMFSourceReader* reader, bool* ended, std::string* error) {
  for (;;) {
    DWORD flags = 0;
    IMFSample* sample = nullptr;
    const HRESULT hr = reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0, nullptr, &flags, nullptr,
                                          &sample);
    if (FAILED(hr)) {
      *error = Failure("a frame could not be decoded", hr);
      return nullptr;
    }
    if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
      Release(sample);
      *ended = true;
      return nullptr;
    }
    if (sample) return sample;
  }
}

// Bytes from one row of a decoded frame to the next (negative: the last row comes first). The
// reader's type says it; where it does not, or says less than the buffer can hold a picture
// with, the rows are taken as wide as the buffer's length allows.
ptrdiff_t RowStride(IMFSourceReader* reader, size_t width, size_t height, size_t length) {
  ptrdiff_t stride = 0;
  IMFMediaType* type = nullptr;
  if (SUCCEEDED(reader->GetCurrentMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &type))) {
    UINT32 said = 0;
    if (SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &said))) stride = static_cast<INT32>(said);
  }
  Release(type);
  const size_t row = static_cast<size_t>(stride < 0 ? -stride : stride);
  if (row >= width * 4 && row * height <= length) return stride;
  if (!height) return 0;
  // Rows of whole blocks of sixteen pixels, when the buffer holds that many; else what divides.
  const size_t blocks = ((width + 15) & ~size_t{15}) * 4;
  if (blocks * height <= length) return static_cast<ptrdiff_t>(length == width * 4 * height ? width * 4 : blocks);
  return static_cast<ptrdiff_t>(length / height / 4 * 4);
}

bool ReadVideoInfoFfprobe(const std::wstring& path, VideoInfo* out, std::string* error) {
  const std::wstring ffprobe = FindFfprobeExecutable();
  if (ffprobe.empty()) return false;
  std::vector<uint8_t> raw;
  const std::vector<std::wstring> args = {
      L"-v", L"error", L"-select_streams", L"v:0", L"-count_frames",
      L"-show_entries", L"stream=width,height,r_frame_rate,nb_read_frames,duration:format=duration",
      L"-of", L"default=noprint_wrappers=1", path,
  };
  if (!RunProcessCaptureStdout(ffprobe, args, &raw, error)) return false;
  std::string text(raw.begin(), raw.end());
  std::istringstream iss(text);
  VideoInfo info;
  std::string line;
  while (std::getline(iss, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n')) line.pop_back();
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string k = line.substr(0, eq);
    const std::string v = line.substr(eq + 1);
    if (k == "width") info.width = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 10));
    else if (k == "height") info.height = static_cast<uint32_t>(std::strtoul(v.c_str(), nullptr, 10));
    else if (k == "nb_read_frames") info.frames = std::strtoull(v.c_str(), nullptr, 10);
    else if (k == "r_frame_rate") {
      const size_t sl = v.find('/');
      if (sl != std::string::npos) {
        const double num = std::strtod(v.substr(0, sl).c_str(), nullptr);
        const double den = std::strtod(v.substr(sl + 1).c_str(), nullptr);
        if (den > 0.0) info.fps = num / den;
      } else {
        info.fps = std::strtod(v.c_str(), nullptr);
      }
    } else if (k == "duration" && v != "N/A") {
      const double d = std::strtod(v.c_str(), nullptr);
      if (d > 0.0 && info.seconds <= 0.0) info.seconds = d;
    }
  }
  if (info.width == 0 || info.height == 0 || info.frames == 0) {
    SetError(error, "FFprobe found no readable video frames");
    return false;
  }
  if (info.seconds <= 0.0 && info.fps > 0.0) info.seconds = static_cast<double>(info.frames) / info.fps;
  *out = info;
  return true;
}

bool ReadVideoFrameFfmpeg(const std::wstring& path, uint64_t index, uint32_t* width, uint32_t* height,
                          std::vector<uint8_t>* rgb, std::string* error) {
  VideoInfo info;
  if (!ReadVideoInfoFfprobe(path, &info, error)) return false;
  if (index >= info.frames) {
    SetError(error, "the video has no such frame");
    return false;
  }
  const std::wstring ffmpeg = FindFfmpegExecutable();
  if (ffmpeg.empty()) return false;
  std::vector<uint8_t> raw;
  const std::vector<std::wstring> args = {
      L"-v", L"error", L"-i", path,
      L"-vf", L"select=eq(n\\," + std::to_wstring(index) + L")",
      L"-vframes", L"1",
      L"-f", L"rawvideo", L"-pix_fmt", L"rgb24", L"pipe:1",
  };
  if (!RunProcessCaptureStdout(ffmpeg, args, &raw, error)) return false;
  const size_t expected = static_cast<size_t>(info.width) * info.height * 3u;
  if (raw.size() < expected) {
    SetError(error, "FFmpeg decoded fewer bytes than expected");
    return false;
  }
  raw.resize(expected);
  *width = info.width;
  *height = info.height;
  *rgb = std::move(raw);
  return true;
}

}  // namespace

bool ReadVideoInfo(const std::wstring& path, VideoInfo* out, std::string* error) {
  Session session;
  if (session.ok()) {
    IMFSourceReader* reader = nullptr;
    VideoInfo info;
    bool file_opened = false;
    std::string mf_error;
    if (OpenRawReader(path, &reader, &info.width, &info.height, &info.fps, &file_opened, &mf_error) ||
        (file_opened && OpenReader(path, &reader, &info.width, &info.height, &info.fps, &mf_error))) {
      PROPVARIANT duration;
      PropVariantInit(&duration);
      if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration)) &&
          duration.vt == VT_UI8) {
        info.seconds = static_cast<double>(duration.uhVal.QuadPart) / 1.0e7;
      }
      PropVariantClear(&duration);
      bool ended = false;
      bool ok = true;
      while (!ended) {
        IMFSample* sample = NextFrame(reader, &ended, &mf_error);
        if (!sample) {
          ok = ended;
          break;
        }
        ++info.frames;
        sample->Release();
      }
      Release(reader);
      if (ok && info.frames > 0) {
        *out = info;
        return true;
      }
    }
    if (ReadVideoInfoFfprobe(path, out, error)) return true;
    SetError(error, mf_error.empty() ? "the video could not be opened" : mf_error);
    return false;
  }
  if (ReadVideoInfoFfprobe(path, out, error)) return true;
  SetError(error, Session::Problem());
  return false;
}

bool ReadVideoFrame(const std::wstring& path, uint64_t index, uint32_t* width, uint32_t* height, std::vector<uint8_t>* rgb,
                    std::string* error) {
  Session session;
  if (!session.ok()) {
    if (ReadVideoFrameFfmpeg(path, index, width, height, rgb, error)) return true;
    SetError(error, Session::Problem());
    return false;
  }
  IMFSourceReader* reader = nullptr;
  double fps = 0;
  std::string mf_error;
  if (!OpenReader(path, &reader, width, height, &fps, &mf_error)) {
    if (ReadVideoFrameFfmpeg(path, index, width, height, rgb, error)) return true;
    SetError(error, mf_error);
    return false;
  }
  bool ended = false;
  IMFSample* sample = nullptr;
  bool sought = false;
  if (index >= 15 && fps > 0.0) {
    const double frame_ticks = 10000000.0 / fps;
    const LONGLONG target_pts = static_cast<LONGLONG>(std::llround(static_cast<double>(index) * frame_ticks));
    const LONGLONG half_frame = std::max<LONGLONG>(1, static_cast<LONGLONG>(frame_ticks * 0.5));
    LONGLONG duration_ticks = 0;
    PROPVARIANT duration;
    PropVariantInit(&duration);
    if (SUCCEEDED(reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE), MF_PD_DURATION, &duration)) &&
        duration.vt == VT_UI8) {
      duration_ticks = static_cast<LONGLONG>(duration.uhVal.QuadPart);
    }
    PropVariantClear(&duration);
    if (duration_ticks > 0 && target_pts >= duration_ticks) {
      ended = true;
      sought = true;
    } else {
      const LONGLONG lead = static_cast<LONGLONG>(frame_ticks * 2.0);
      const LONGLONG seek_pts = target_pts > lead ? target_pts - lead : 0;
      PROPVARIANT pos;
      PropVariantInit(&pos);
      pos.vt = VT_I8;
      pos.hVal.QuadPart = seek_pts;
      if (SUCCEEDED(reader->SetCurrentPosition(GUID_NULL, pos))) {
        bool first = true;
        bool fell_back = false;
        for (;;) {
          IMFSample* cur = NextFrame(reader, &ended, error);
          if (!cur) break;
          LONGLONG pts = 0;
          if (FAILED(cur->GetSampleTime(&pts)) || (first && pts > target_pts + half_frame)) {
            Release(cur);
            fell_back = true;
            break;
          }
          first = false;
          if (pts + half_frame >= target_pts) {
            if (pts <= target_pts + half_frame) {
              sample = cur;
            } else {
              Release(cur);
              ended = true;
            }
            break;
          }
          Release(cur);
        }
        if (fell_back) {
          PROPVARIANT zero;
          PropVariantInit(&zero);
          zero.vt = VT_I8;
          zero.hVal.QuadPart = 0;
          reader->SetCurrentPosition(GUID_NULL, zero);
          ended = false;
        } else {
          sought = true;
        }
      }
    }
  }
  if (!sought) {
    for (uint64_t i = 0; i <= index; ++i) {
      Release(sample);
      sample = NextFrame(reader, &ended, error);
      if (!sample) break;
    }
  }
  bool ok = false;
  if (!sample) {
    if (ended) *error = "the video has no such frame";
  } else {
    IMFMediaBuffer* buffer = nullptr;
    if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buffer))) {
      const size_t w = *width, h = *height;
      IMF2DBuffer* planar = nullptr;
      BYTE* top = nullptr;
      LONG pitch = 0;
      BYTE* bytes = nullptr;
      DWORD length = 0;
      rgb->resize(w * h * 3);
      // The first row and the way to the next, when the buffer says; else rows of four bytes a
      // pixel from the top.
      if (SUCCEEDED(buffer->QueryInterface(IID_PPV_ARGS(&planar))) && SUCCEEDED(planar->Lock2D(&top, &pitch))) {
        for (size_t y = 0; y < h; ++y) {
          const BYTE* from = top + static_cast<ptrdiff_t>(y) * pitch;
          uint8_t* to = rgb->data() + y * w * 3;
          for (size_t x = 0; x < w; ++x, from += 4, to += 3) {
            to[0] = from[2];
            to[1] = from[1];
            to[2] = from[0];
          }
        }
        planar->Unlock2D();
        ok = true;
      } else if (SUCCEEDED(buffer->Lock(&bytes, nullptr, &length))) {
        // A plain buffer: its rows are as long as the decoder made them, which is wider than the
        // picture when the picture's width is not whole blocks (1550 comes as 1552).
        const ptrdiff_t stride = RowStride(reader, w, h, length);
        const size_t row = static_cast<size_t>(stride < 0 ? -stride : stride);
        if (row >= w * 4 && row * h <= length) {
          const BYTE* first = stride < 0 ? bytes + row * (h - 1) : bytes;
          for (size_t y = 0; y < h; ++y) {
            const BYTE* from = first + static_cast<ptrdiff_t>(y) * stride;
            uint8_t* to = rgb->data() + y * w * 3;
            for (size_t x = 0; x < w; ++x, from += 4, to += 3) {
              to[0] = from[2];
              to[1] = from[1];
              to[2] = from[0];
            }
          }
          ok = true;
        }
        buffer->Unlock();
      }
      Release(planar);
      Release(buffer);
    }
    if (!ok) *error = "the frame's picture could not be read";
  }
  Release(sample);
  Release(reader);
  return ok;
}

}  // namespace gta6d
