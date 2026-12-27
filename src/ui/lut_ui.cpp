// The film's LUT on the Look page (core/cube_lut.h): choosing a .cube file, of which the film's folder gets a copy
// (ui/luts.h), and taking it out again. How much of it shows is a row of the page as the others are.

#include <chrono>
#include <future>
#include <string>

#include "ui/director_ui.h"
#include "ui/luts.h"
#include "ui/ui_parts.h"

namespace gta6d::ui {

void DirectorUi::ChooseLut() {
  if (lut_pick_.valid() || export_folder_.valid() || diagnostics_pick_.valid()) return;   // one such window at a time
  lut_pick_film_ = doc_->serial();
  lut_pick_ = std::async(std::launch::async, PickLut, doc_->file_path());
}

// Each frame: the file chosen in Windows' window, once it is there.
void DirectorUi::TakeChosenLut() {
  if (!lut_pick_.valid() || lut_pick_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  const LutPicked picked = lut_pick_.get();
  if (!picked.error.empty()) {
    Notify("That LUT cannot be used: " + picked.error + ".", 2);
  } else if (!picked.name.empty() && lut_pick_film_ != doc_->serial()) {
    Notify("Another film was opened meanwhile. Choose the LUT again.", 2);
  } else if (!picked.name.empty() && doc_->film().look.lut != picked.name) {
    doc_->EditFilm("LUT")->look.lut = picked.name;
  }
}

void DirectorUi::DrawLutFile() {
  const std::string name = doc_->film().look.lut;
  const ImVec2 at = ImGui::GetCursorScreenPos();
  label_indent_ = KeyGutter();
  RowLabel("LUT");
  label_indent_ = 0;
  const ImVec2 min = ImGui::GetCursorScreenPos();
  const float right = at.x + row_width_;
  const LutNow now = host_->Lut();
  std::string tip = "A 3D LUT (.cube) over the finished picture, before the vignette and the grain, the same in stills and videos. It "
                    "is made for a normal display picture, not for log footage. A copy is kept in a LUTs folder beside the film";
  if (!name.empty() && now.size > 0) {
    tip = (now.title.empty() ? name : now.title) + ", " + std::to_string(now.size) + " points a side. Click to choose another. " + tip;
  }
  const std::string shown = lut_pick_.valid() ? "Choosing\xE2\x80\xA6" : name.empty() ? "Load .cube\xE2\x80\xA6" : name.substr(0, name.rfind('.'));
  if (TextButton("##lut", shown.c_str(), min, ImVec2(name.empty() ? right : right - px(32), min.y + px(28)), tip)) ChooseLut();
  NoteBox("look:lut");
  if (!name.empty() && IconButton("##no-lut", Icon::Close, ImVec2(right - px(26), min.y + px(1)), px(26), "Take the LUT out of the film", {})) {
    doc_->EditFilm("Remove LUT")->look.lut.clear();
  }
  if (!name.empty()) NoteBox("look:lut:remove");
  ImGui::SetCursorScreenPos(ImVec2(at.x, at.y + px(34)));
  if (!name.empty() && !now.problem.empty()) {
    Note(fonts_.caption, at.x, at.y + px(34), row_width_, ("It does not show: " + now.problem + ".").c_str(), color::Accent());
    ImGui::SetCursorScreenPos(ImVec2(at.x, ImGui::GetCursorScreenPos().y + px(6)));
  }
  ImGui::Dummy(ImVec2(row_width_, 0));
}

}  // namespace gta6d::ui
