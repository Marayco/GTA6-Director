#include "plugin/update_check.h"

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

#include "core/json.h"
#include "plugin/commands.h"
#include "plugin/keys.h"
#include "plugin/log.h"

namespace gta6d::update_check {
namespace {

using HInternet = void*;

constexpr DWORD kAccessTypeAutomaticProxy = 4;
constexpr DWORD kAccessTypeDefaultProxy = 0;
constexpr DWORD kFlagSecure = 0x00800000u;
constexpr DWORD kQueryStatusCode = 19u;
constexpr DWORD kQueryEtag = 54u;
constexpr DWORD kQueryFlagNumber = 0x20000000u;
constexpr DWORD kRecheckIntervalMs = 15u * 60u * 1000u;   // periodic in-session check (ETag-cached)
constexpr wchar_t kDefaultHost[] = L"api.github.com";
constexpr wchar_t kStablePath[] = L"/repos/Marayco/GTA6-Director/releases/latest";
constexpr wchar_t kReleasesPath[] = L"/repos/Marayco/GTA6-Director/releases?per_page=10";
constexpr char kDefaultReleaseUrl[] = "https://github.com/Marayco/GTA6-Director/releases/latest";

using FnWinHttpOpen = HInternet(WINAPI*)(LPCWSTR, DWORD, LPCWSTR, LPCWSTR, DWORD);
using FnWinHttpSetTimeouts = BOOL(WINAPI*)(HInternet, int, int, int, int);
using FnWinHttpConnect = HInternet(WINAPI*)(HInternet, LPCWSTR, WORD, DWORD);
using FnWinHttpOpenRequest = HInternet(WINAPI*)(HInternet, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR, LPCWSTR*, DWORD);
using FnWinHttpSendRequest = BOOL(WINAPI*)(HInternet, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR);
using FnWinHttpReceiveResponse = BOOL(WINAPI*)(HInternet, LPVOID);
using FnWinHttpQueryHeaders = BOOL(WINAPI*)(HInternet, DWORD, LPCWSTR, LPVOID, LPDWORD, LPDWORD);
using FnWinHttpQueryDataAvailable = BOOL(WINAPI*)(HInternet, LPDWORD);
using FnWinHttpReadData = BOOL(WINAPI*)(HInternet, LPVOID, DWORD, LPDWORD);
using FnWinHttpCloseHandle = BOOL(WINAPI*)(HInternet);

std::mutex g_mutex;
State g_state;
HANDLE g_thread = nullptr;
HANDLE g_stop_event = nullptr;
HANDLE g_wake_event = nullptr;
std::atomic<bool> g_stopping{false};
std::atomic<int> g_wanted_channel{0};   // 0 = Stable, 1 = Beta
std::mutex g_http_mutex;
HInternet g_active_session = nullptr;
FnWinHttpCloseHandle g_active_close = nullptr;

struct SemVer {
  int major = 0;
  int minor = 0;
  int patch = 0;
  bool prerelease = false;
  int pre_num = 0;
  bool valid = false;
};

SemVer ParseSemVer(std::string_view text) {
  SemVer v;
  if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.remove_prefix(1);
  int parts[3] = {0, 0, 0};
  size_t pos = 0;
  for (int i = 0; i < 3; ++i) {
    if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) return v;
    int val = 0;
    while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
      val = val * 10 + (text[pos] - '0');
      ++pos;
    }
    parts[i] = val;
    if (i < 2) {
      if (pos >= text.size() || text[pos] != '.') return v;
      ++pos;
    }
  }
  v.major = parts[0];
  v.minor = parts[1];
  v.patch = parts[2];
  const std::string_view rest = text.substr(pos);
  if (rest.rfind("-beta", 0) == 0) {
    v.prerelease = true;
    // Extract trailing beta sequence number (e.g. "-beta3", "-beta.2").
    size_t d = rest.size();
    while (d > 0 && std::isdigit(static_cast<unsigned char>(rest[d - 1]))) --d;
    if (d < rest.size()) {
      int num = 0;
      for (size_t i = d; i < rest.size(); ++i) num = num * 10 + (rest[i] - '0');
      v.pre_num = num;
    }
  }
  v.valid = true;
  return v;
}

bool IsNewer(const SemVer& remote, const SemVer& local) {
  if (!remote.valid || !local.valid) return false;
  if (remote.major != local.major) return remote.major > local.major;
  if (remote.minor != local.minor) return remote.minor > local.minor;
  if (remote.patch != local.patch) return remote.patch > local.patch;
  if (local.prerelease && !remote.prerelease) return true;
  if (!local.prerelease && remote.prerelease) return false;
  return remote.pre_num > local.pre_num;
}

std::string FormatReleaseDate(std::string_view iso) {
  if (iso.size() < 10 || iso[4] != '-' || iso[7] != '-') return {};
  if (!std::isdigit(static_cast<unsigned char>(iso[5])) || !std::isdigit(static_cast<unsigned char>(iso[6])) ||
      !std::isdigit(static_cast<unsigned char>(iso[8])) || !std::isdigit(static_cast<unsigned char>(iso[9]))) {
    return {};
  }
  const int month = (iso[5] - '0') * 10 + (iso[6] - '0');
  const int day = (iso[8] - '0') * 10 + (iso[9] - '0');
  if (month < 1 || month > 12 || day < 1 || day > 31) return {};
  static constexpr const char* kMonths[12] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                              "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
  char buf[24];
  std::snprintf(buf, sizeof(buf), "%s %d", kMonths[month - 1], day);
  return buf;
}

std::string CleanMarkdownBullet(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (size_t i = 0; i < raw.size(); ++i) {
    const char c = raw[i];
    if (c == '*' && i + 1 < raw.size() && raw[i + 1] == '*') {
      ++i;
      continue;
    }
    if (c == '`') continue;
    if (c == '[') {
      const size_t close = raw.find(']', i + 1);
      if (close != std::string_view::npos && close + 1 < raw.size() && raw[close + 1] == '(') {
        const size_t end = raw.find(')', close + 2);
        if (end != std::string_view::npos) {
          out.append(raw.substr(i + 1, close - i - 1));
          i = end;
          continue;
        }
      }
    }
    if (static_cast<unsigned char>(c) < 0x20) {
      if (!out.empty() && out.back() != ' ') out.push_back(' ');
    } else {
      out.push_back(c);
    }
  }
  while (!out.empty() && out.front() == ' ') out.erase(out.begin());
  while (!out.empty() && out.back() == ' ') out.pop_back();
  return out;
}

std::vector<std::string> ExtractNotes(std::string_view body) {
  std::vector<std::string> notes;
  bool in_code = false;
  size_t start = 0;
  while (start < body.size() && notes.size() < 6) {
    size_t end = body.find('\n', start);
    if (end == std::string_view::npos) end = body.size();
    std::string_view line = body.substr(start, end - start);
    if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
    start = end + 1;
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) line.remove_prefix(1);
    if (line.size() >= 3 && line.substr(0, 3) == "```") {
      in_code = !in_code;
      continue;
    }
    if (in_code) continue;
    if (line.size() > 2 && line[0] == '-' && line[1] == ' ') {
      std::string clean = CleanMarkdownBullet(line.substr(2));
      if (!clean.empty()) notes.push_back(std::move(clean));
    }
  }
  return notes;
}

enum class FetchResult { Error, NotModified, Ok };

FetchResult FetchHttps(const wchar_t* host, WORD port, const wchar_t* path, bool secure,
                       const std::wstring& etag_in, std::string* body, std::wstring* etag_out) {
  HMODULE mod = LoadLibraryW(L"winhttp.dll");
  if (!mod) return FetchResult::Error;
  const auto pOpen = reinterpret_cast<FnWinHttpOpen>(GetProcAddress(mod, "WinHttpOpen"));
  const auto pTimeouts = reinterpret_cast<FnWinHttpSetTimeouts>(GetProcAddress(mod, "WinHttpSetTimeouts"));
  const auto pConnect = reinterpret_cast<FnWinHttpConnect>(GetProcAddress(mod, "WinHttpConnect"));
  const auto pOpenReq = reinterpret_cast<FnWinHttpOpenRequest>(GetProcAddress(mod, "WinHttpOpenRequest"));
  const auto pSend = reinterpret_cast<FnWinHttpSendRequest>(GetProcAddress(mod, "WinHttpSendRequest"));
  const auto pRecv = reinterpret_cast<FnWinHttpReceiveResponse>(GetProcAddress(mod, "WinHttpReceiveResponse"));
  const auto pQueryHeaders = reinterpret_cast<FnWinHttpQueryHeaders>(GetProcAddress(mod, "WinHttpQueryHeaders"));
  const auto pQueryAvail = reinterpret_cast<FnWinHttpQueryDataAvailable>(GetProcAddress(mod, "WinHttpQueryDataAvailable"));
  const auto pRead = reinterpret_cast<FnWinHttpReadData>(GetProcAddress(mod, "WinHttpReadData"));
  const auto pClose = reinterpret_cast<FnWinHttpCloseHandle>(GetProcAddress(mod, "WinHttpCloseHandle"));
  if (!pOpen || !pConnect || !pOpenReq || !pSend || !pRecv || !pQueryHeaders || !pQueryAvail || !pRead || !pClose) {
    FreeLibrary(mod);
    return FetchResult::Error;
  }

  HInternet session = pOpen(L"GTA6-Director", kAccessTypeAutomaticProxy, nullptr, nullptr, 0);
  if (!session) session = pOpen(L"GTA6-Director", kAccessTypeDefaultProxy, nullptr, nullptr, 0);
  if (!session) {
    FreeLibrary(mod);
    return FetchResult::Error;
  }
  if (pTimeouts) pTimeouts(session, 2500, 2500, 2500, 2500);
  {
    std::lock_guard<std::mutex> lock(g_http_mutex);
    if (g_stopping.load(std::memory_order_acquire)) {
      pClose(session);
      FreeLibrary(mod);
      return FetchResult::Error;
    }
    g_active_session = session;
    g_active_close = pClose;
  }

  FetchResult result = FetchResult::Error;
  HInternet connect = pConnect(session, host, port, 0);
  HInternet request = nullptr;
  if (connect) {
    request = pOpenReq(connect, L"GET", path, nullptr, nullptr, nullptr, secure ? kFlagSecure : 0u);
  }
  if (request) {
    std::wstring headers = L"Accept: application/vnd.github+json\r\n";
    if (!etag_in.empty()) {
      headers += L"If-None-Match: ";
      headers += etag_in;
      headers += L"\r\n";
    }
    if (pSend(request, headers.c_str(), static_cast<DWORD>(headers.size()), nullptr, 0, 0, 0) && pRecv(request, nullptr)) {
      DWORD status = 0;
      DWORD status_size = sizeof(status);
      if (pQueryHeaders(request, kQueryStatusCode | kQueryFlagNumber, nullptr, &status, &status_size, nullptr)) {
        if (status == 304) {
          result = FetchResult::NotModified;
        } else if (status == 200) {
          if (etag_out) {
            wchar_t etag_buf[256]{};
            DWORD etag_bytes = sizeof(etag_buf);
            if (pQueryHeaders(request, kQueryEtag, nullptr, etag_buf, &etag_bytes, nullptr) && etag_bytes > 0) {
              const size_t chars = std::min<size_t>(etag_bytes / sizeof(wchar_t), std::size(etag_buf) - 1);
              etag_out->assign(etag_buf, chars);
              while (!etag_out->empty() && etag_out->back() == L'\0') etag_out->pop_back();
            }
          }
          std::string out;
          constexpr size_t kMaxBytes = 512 * 1024;
          while (!g_stopping.load(std::memory_order_acquire) && out.size() < kMaxBytes) {
            DWORD avail = 0;
            if (!pQueryAvail(request, &avail) || avail == 0) break;
            const DWORD chunk = static_cast<DWORD>(std::min<size_t>(avail, std::min<size_t>(16384, kMaxBytes - out.size())));
            const size_t prev = out.size();
            out.resize(prev + chunk);
            DWORD read = 0;
            if (!pRead(request, out.data() + prev, chunk, &read)) {
              out.resize(prev);
              break;
            }
            out.resize(prev + read);
            if (read == 0) break;
          }
          if (!out.empty()) {
            *body = std::move(out);
            result = FetchResult::Ok;
          }
        }
      }
    }
  }

  if (request) pClose(request);
  if (connect) pClose(connect);
  {
    std::lock_guard<std::mutex> lock(g_http_mutex);
    if (g_active_session == session) {
      g_active_session = nullptr;
      g_active_close = nullptr;
      pClose(session);
    }
  }
  FreeLibrary(mod);
  return result;
}

bool ParseReleaseObject(const json::Value& obj, bool allow_beta, const SemVer& local, State* out, SemVer* out_ver) {
  if (!obj.is_object()) return false;
  if (const json::Value* draft = obj.Find("draft"); draft && draft->as_bool(false)) return false;
  const bool pre = obj.Find("prerelease") && obj.Find("prerelease")->as_bool(false);
  if (pre && !allow_beta) return false;
  const json::Value* tag = obj.Find("tag_name");
  if (!tag || !tag->is_string()) return false;
  const std::string tag_str = tag->as_string();
  const SemVer remote = ParseSemVer(tag_str);
  if (!IsNewer(remote, local)) return false;

  State found;
  found.available = true;
  found.is_beta = pre || remote.prerelease;
  found.version = (!tag_str.empty() && (tag_str[0] == 'v' || tag_str[0] == 'V')) ? tag_str.substr(1) : tag_str;
  if (const json::Value* pub = obj.Find("published_at"); pub && pub->is_string()) {
    found.date = FormatReleaseDate(pub->as_string());
  }
  if (const json::Value* url = obj.Find("html_url"); url && url->is_string() && !url->as_string().empty()) {
    found.url = url->as_string();
  } else {
    found.url = kDefaultReleaseUrl;
  }
  if (const json::Value* notes = obj.Find("body"); notes && notes->is_string()) {
    found.notes = ExtractNotes(notes->as_string());
  }
  *out = std::move(found);
  *out_ver = remote;
  return true;
}

void RunCheck(UpdateChannel channel, std::wstring* etag) {
  const bool allow_beta = channel == UpdateChannel::Beta;
  std::string body;
  std::wstring new_etag;
  const FetchResult fetched = FetchHttps(kDefaultHost, 443, allow_beta ? kReleasesPath : kStablePath, true,
                                         etag ? *etag : std::wstring(), &body, &new_etag);
  if (fetched != FetchResult::Ok || g_stopping.load(std::memory_order_acquire)) {
    return;
  }
  if (etag && !new_etag.empty()) *etag = std::move(new_etag);

  json::Value root;
  if (!json::Parse(body, &root, nullptr)) return;
  const SemVer local = ParseSemVer(kPluginVersion);
  State best;
  SemVer best_ver;

  if (allow_beta && root.is_array()) {
    for (const json::Value& entry : root.items()) {
      State cand;
      SemVer cand_ver;
      if (!ParseReleaseObject(entry, true, local, &cand, &cand_ver)) continue;
      if (!best.available || IsNewer(cand_ver, best_ver)) {
        best = std::move(cand);
        best_ver = cand_ver;
      }
    }
  } else if (root.is_object()) {
    ParseReleaseObject(root, allow_beta, local, &best, &best_ver);
  }

  bool log_new = false;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    log_new = best.available && (!g_state.available || g_state.version != best.version);
    g_state = std::move(best);
  }
  if (log_new) {
    log::Line("update (%s): version %s is available (installed %s)", allow_beta ? "beta" : "stable",
              Get().version.c_str(), kPluginVersion);
  }
}

DWORD WINAPI CheckWorker(LPVOID) {
  if (g_stop_event && WaitForSingleObject(g_stop_event, 3000) != WAIT_TIMEOUT) return 0;
  if (g_stopping.load(std::memory_order_acquire)) return 0;

  wchar_t opt[16]{};
  if (GetEnvironmentVariableW(L"GTA6D_CHECK_UPDATES", opt, static_cast<DWORD>(std::size(opt))) == 1 && opt[0] == L'0') {
    return 0;
  }

  g_wanted_channel.store(keys::Get().update_channel == UpdateChannel::Beta ? 1 : 0, std::memory_order_release);
  int checked = -1;
  std::wstring etag;
  HANDLE waits[2] = {g_stop_event, g_wake_event};
  while (!g_stopping.load(std::memory_order_acquire)) {
    const int want = g_wanted_channel.load(std::memory_order_acquire);
    if (want != checked) {
      checked = want;
      etag.clear();
      {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state = State{};
      }
    }
    RunCheck(want == 1 ? UpdateChannel::Beta : UpdateChannel::Stable, &etag);
    if (g_stopping.load(std::memory_order_acquire)) break;
    const DWORD res = WaitForMultipleObjects(2, waits, FALSE, kRecheckIntervalMs);
    if (res == WAIT_OBJECT_0 || res == WAIT_FAILED) break;
  }
  return 0;
}

std::wstring ToWide(const std::string& s) {
  if (s.empty()) return {};
  const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring w(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), n);
  return w;
}

}  // namespace

void Init() {
  if (g_thread) return;
  g_stopping.store(false, std::memory_order_release);
  g_stop_event = CreateEventW(nullptr, TRUE, FALSE, nullptr);
  g_wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  g_thread = CreateThread(nullptr, 0, &CheckWorker, nullptr, 0, nullptr);
}

void SetChannel(UpdateChannel channel) {
  const int want = channel == UpdateChannel::Beta ? 1 : 0;
  if (g_wanted_channel.exchange(want, std::memory_order_acq_rel) != want && g_wake_event) {
    SetEvent(g_wake_event);
  }
}

bool Shutdown() {
  g_stopping.store(true, std::memory_order_release);
  if (g_stop_event) SetEvent(g_stop_event);
  {
    std::lock_guard<std::mutex> lock(g_http_mutex);
    if (g_active_session && g_active_close) {
      g_active_close(g_active_session);
      g_active_session = nullptr;
      g_active_close = nullptr;
    }
  }
  bool clean = true;
  if (g_thread) {
    clean = WaitForSingleObject(g_thread, 4000) == WAIT_OBJECT_0;
    CloseHandle(g_thread);
    g_thread = nullptr;
  }
  if (g_wake_event) {
    CloseHandle(g_wake_event);
    g_wake_event = nullptr;
  }
  if (g_stop_event) {
    CloseHandle(g_stop_event);
    g_stop_event = nullptr;
  }
  return clean;
}

State Get() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_state;
}

std::wstring FindPackagedLauncher() {
  HMODULE self = nullptr;
  if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                          reinterpret_cast<LPCWSTR>(&FindPackagedLauncher), &self) || !self) {
    return {};
  }
  wchar_t path[MAX_PATH * 4]{};
  const DWORD len = GetModuleFileNameW(self, path, static_cast<DWORD>(std::size(path)));
  if (len == 0 || len >= std::size(path)) return {};
  std::wstring dir(path, len);
  for (int up = 0; up < 4; ++up) {
    const size_t slash = dir.find_last_of(L"\\/");
    if (slash == std::wstring::npos) break;
    dir.resize(slash);
    const std::wstring cmd = dir + L"\\GTA6 Director.cmd";
    const std::wstring ver = dir + L"\\program\\version.txt";
    if (GetFileAttributesW(cmd.c_str()) != INVALID_FILE_ATTRIBUTES &&
        GetFileAttributesW(ver.c_str()) != INVALID_FILE_ATTRIBUTES) {
      return cmd;
    }
  }
  return {};
}

bool Open(std::string* error) {
  AllowSetForegroundWindow(ASFW_ANY);
  // Packaged install: run the built-in updater directly (downloads, verifies SHA-256, replaces
  // files without overwrite prompts, and hot-reloads the new plugin right into the running game).
  const std::wstring launcher = FindPackagedLauncher();
  if (!launcher.empty()) {
    const std::wstring args = L"/c \"\"" + launcher + L"\" update\"";
    const HINSTANCE launched = ShellExecuteW(nullptr, L"open", L"cmd.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(launched) > 32) return true;
  }
  // Mod-loader (.asi) or source install fallback: open the release page in the browser.
  std::string url;
  {
    std::lock_guard<std::mutex> lock(g_mutex);
    url = g_state.url.empty() ? std::string(kDefaultReleaseUrl) : g_state.url;
  }
  if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) url = kDefaultReleaseUrl;
  const HINSTANCE result = ShellExecuteW(nullptr, L"open", ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
  if (reinterpret_cast<INT_PTR>(result) <= 32) {
    if (error) *error = "Could not start the updater or open the release page.";
    return false;
  }
  return true;
}

}  // namespace gta6d::update_check
