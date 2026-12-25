#include "plugin/switched_off.h"

#include <string>

#include "plugin/log.h"
#include "ui/files.h"

namespace gta6d::switched_off {
namespace {

SwitchedOff g_read;   // written by Load alone, before any other thread of the plugin's is there

}  // namespace

void Load() {
  const std::string home = ui::HomeFolder();
  const std::string path = home + "\\switched-off.txt";
  if (home.empty() || !ui::FileExists(path)) return;
  std::string text, error;
  if (!ui::ReadText(path, &text, &error)) {
    log::Line("switched off: nothing, %s could not be read: %s", path.c_str(), error.c_str());
    return;
  }
  g_read = ReadSwitchedOff(text);
  log::Line("switched off by %s: %s", path.c_str(), g_read.any() ? SwitchedOffNames(g_read).c_str() : "nothing");
  for (const std::string& name : g_read.unknown) log::Line("switched off: no part is called \"%s\"", name.c_str());
}

bool Is(SwitchedPart part) { return g_read.Is(part); }

}  // namespace gta6d::switched_off
