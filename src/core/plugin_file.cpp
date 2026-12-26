#include "core/plugin_file.h"

#include <cwctype>

namespace gta6d {
namespace {

constexpr std::wstring_view kStem = L"gta6director";

std::wstring FileName(std::wstring_view path) {
  const size_t slash = path.find_last_of(L"\\/");
  std::wstring name(slash == std::wstring_view::npos ? path : path.substr(slash + 1));
  for (wchar_t& letter : name) letter = static_cast<wchar_t>(std::towlower(letter));
  return name;
}

bool Ends(const std::wstring& name, std::wstring_view with) {
  return name.size() > with.size() && std::wstring_view(name).substr(name.size() - with.size()) == with;
}

}  // namespace

std::wstring CopyName(uint32_t process, uint64_t moment, std::wstring_view tag) {
  std::wstring hex;
  do {
    hex.insert(hex.begin(), L"0123456789abcdef"[moment & 15]);
    moment >>= 4;
  } while (moment != 0);
  std::wstring name(kStem);
  name += L"-" + std::to_wstring(process) + L"-" + hex;
  if (!tag.empty()) name += L"-" + std::wstring(tag);
  return name + L".dll";
}

bool IsCopyOfTheTool(std::wstring_view path) {
  const std::wstring name = FileName(path);
  if (!Ends(name, L".dll") || name.compare(0, kStem.size(), kStem) != 0) return false;
  size_t at = kStem.size();
  const auto run = [&](std::wstring_view letters) {   // a dash and at least one of these
    if (name[at] != L'-') return false;
    const size_t from = ++at;
    while (letters.find(name[at]) != std::wstring_view::npos) ++at;
    return at > from;
  };
  if (!run(L"0123456789") || !run(L"0123456789abcdef")) return false;
  if (name[at] == L'-' && !run(L"abcdefghijklmnopqrstuvwxyz0123456789")) return false;
  return at == name.size() - 4;
}

bool IsLoadedAsMod(std::wstring_view path) {
  const std::wstring name = FileName(path);
  return Ends(name, L".asi") || (Ends(name, L".dll") && !IsCopyOfTheTool(path));
}

}  // namespace gta6d
