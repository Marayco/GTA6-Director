// Help > Save diagnostic, Open diagnostic folder and Change diagnostic folder: one zip for a bug report, made by the host
// (Host::SaveDiagnostic) while the editor goes on. Or Help > Open log folder, where the host cannot make one.

#include <chrono>
#include <cstdio>
#include <ctime>
#include <string>

#include "ui/director_ui.h"
#include "ui/files.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {
namespace {

std::string NameNow() {
  const std::time_t now = std::time(nullptr);
  std::tm at{};
  localtime_s(&at, &now);
  char text[64];
  std::strftime(text, sizeof(text), "GTA6 Director diagnostic %Y-%m-%d %H%M%S.zip", &at);
  return text;
}

}  // namespace

// The folder, or empty with the person told why.
std::string DirectorUi::DiagnosticsFolderOrSay() {
  const std::string folder = DiagnosticsFolder(settings_.diagnostics_folder);
  if (!folder.empty()) return folder;
  Notify(settings_.diagnostics_folder.empty() ? "Windows does not let the game write to Documents. Choose another folder with Help > Change diagnostic folder."
                                              : "The game cannot write to the diagnostic folder " + settings_.diagnostics_folder +
                                                    ". Choose another with Help > Change diagnostic folder.",
         2);
  return {};
}

void DirectorUi::SaveDiagnostic() {
  if (!diagnostic_saving_.empty()) return;
  const std::string folder = DiagnosticsFolderOrSay();
  if (folder.empty()) return;
  const std::string path = folder + (folder.back() == '\\' ? "" : "\\") + NameNow();
  std::string error;
  if (!host_->SaveDiagnostic(path, &error)) {
    Notify("The diagnostic cannot be saved: " + error + ".", 2);
    return;
  }
  diagnostic_saving_ = path;
  Notify("Saving a diagnostic. You can go on meanwhile.");
}

void DirectorUi::ShowDiagnostics() {
  const std::string folder = DiagnosticsFolderOrSay();
  std::string error;
  if (!folder.empty() && !ShowFolder(folder, &error)) Notify("The diagnostic folder cannot be shown: " + error, 2);
}

void DirectorUi::ShowLogs() {
  std::string error;
  if (!ShowFolder(host_->LogFolder(), &error)) Notify("The log folder cannot be shown: " + error, 2);
}

void DirectorUi::ChooseDiagnosticsFolder() {
  if (PickingFile()) return;   // one such window at a time
  diagnostics_pick_ = std::async(std::launch::async, PickDiagnosticsFolder);
}

// Each frame: the folder chosen in Windows' window, and the zip, once they are there.
void DirectorUi::FollowDiagnostics() {
  if (diagnostics_pick_.valid() && diagnostics_pick_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    const std::string chosen = diagnostics_pick_.get();
    if (!chosen.empty() && DiagnosticsFolder(chosen).empty()) {
      Notify("The game cannot write to " + chosen + ". Choose another folder.", 2);
    } else if (!chosen.empty()) {
      Settings next = settings_;
      next.diagnostics_folder = chosen;
      ChangeSettings(next);
      Notify("Diagnostics are saved to " + chosen + " from now on.", 1);
    }
  }
  std::string error;
  if (diagnostic_saving_.empty() || !host_->DiagnosticDone(&error)) return;
  if (error.empty()) {
    Notify("The diagnostic is saved: " + diagnostic_saving_ + ". Look through it before you post it in public.", 1);
    if (settings_.open_diagnostics_after_save) {
      std::string show_error;
      if (!ShowFile(diagnostic_saving_, &show_error)) ShowDiagnostics();
    }
  } else {
    Notify("The diagnostic could not be saved: " + error + ".", 2);
  }
  diagnostic_saving_.clear();
}

}  // namespace gta6d::ui
