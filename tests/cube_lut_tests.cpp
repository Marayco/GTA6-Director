// A LUT read from a .cube file (core/cube_lut.h): what the format allows and what it does not, told so that a person can act
// on it, and the colours it makes: its own points exactly, straight between them, greys grey, its domain honoured.

#include "core/cube_lut.h"

#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>

#include "check.h"
#include "core/film.h"
#include "core/film_io.h"

using namespace gta6d;

namespace {

bool Near(float a, float b, float slack = 1e-5f) { return std::fabs(a - b) <= slack; }

using Colours = std::function<void(const float in[3], float out[3])>;

std::string Cube(int size, const Colours& make, const std::string& head = "", float low = 0, float high = 1) {
  std::string text = head + "LUT_3D_SIZE " + std::to_string(size) + "\n";
  char line[96];
  for (int b = 0; b < size; ++b) {
    for (int g = 0; g < size; ++g) {
      for (int r = 0; r < size; ++r) {
        const auto at = [&](int i) { return low + (high - low) * static_cast<float>(i) / static_cast<float>(size - 1); };
        const float in[3] = {at(r), at(g), at(b)};
        float out[3];
        make(in, out);
        std::snprintf(line, sizeof(line), "%.7f %.7f %.7f\n", out[0], out[1], out[2]);
        text += line;
      }
    }
  }
  return text;
}

void Same(const float in[3], float out[3]) {
  for (int i = 0; i < 3; ++i) out[i] = in[i];
}
// Red and blue change places, green is turned round.
void Swapped(const float in[3], float out[3]) {
  out[0] = in[2];
  out[1] = 1 - in[1];
  out[2] = in[0];
}

CubeLut Read(const std::string& text) {
  CubeLut lut;
  std::string error;
  CHECK(ReadCubeLut(text, &lut, &error));
  if (!error.empty()) std::printf("%s\n", error.c_str());
  return lut;
}

std::string Refused(const std::string& text) {
  CubeLut lut;
  lut.size = 99;
  std::string error;
  CHECK(!ReadCubeLut(text, &lut, &error) && lut.size == 99);
  CHECK(!error.empty() && !ReadCubeLut(text, &lut, nullptr));
  return error;
}

bool Has(const std::string& text, const char* part) { return text.find(part) != std::string::npos; }

void EverySizeIsRead() {
  for (const int size : {2, 3, 17, 33, 65}) {
    const CubeLut lut = Read(Cube(size, Swapped));
    CHECK(lut.size == size && lut.table.size() == static_cast<size_t>(size) * size * size * 3);
    float colour[3] = {0.2f, 0.7f, 0.9f};
    ApplyLut(lut, 1, colour);
    CHECK(Near(colour[0], 0.9f) && Near(colour[1], 0.3f) && Near(colour[2], 0.2f));
  }
}

void TheFormatAsProgramsWriteIt() {
  std::string text = "\xEF\xBB\xBF# Made by hand\r\nTITLE \"Warm evening\"\r\n\r\nDOMAIN_MIN 0.0 0 0\r\nDOMAIN_MAX 1 1.0 1e0\r\nLUT_IN_VIDEO_RANGE\r\n";
  std::string table = Cube(2, Same);
  std::string crlf;
  for (const char c : table) crlf += c == '\n' ? std::string("\r\n") : std::string(1, c);
  const CubeLut lut = Read(text + "  " + crlf + "\r\n# end\r\n");
  CHECK(lut.title == "Warm evening" && lut.size == 2 && lut.high[2] == 1);
  CHECK(Read("LUT_3D_SIZE 2\n0 0 0\n1 0 0\n0 1 0\n+1 1 0\n\t0 0 1\n1 0 1\n0\t1 1\n1 1 1").table.size() == 24);
  CHECK(Read("LUT_3D_SIZE 2\n-.1 1e-60 0\n1 0 0\n0 1 0\n1 1 0\n0 0 1\n1 0 1\n0 1 1\n1.5 1 1").table[1] == 0);
  const CubeLut range = Read("LUT_3D_INPUT_RANGE -0.5 1.5\n" + Cube(3, Same));
  CHECK(range.low[0] == -0.5f && range.high[2] == 1.5f);
  CHECK(Read(Cube(2, Same)).id != Read(Cube(2, Same)).id);
}

void WhatIsWrongIsSaid() {
  CHECK(Has(Refused("LUT_1D_SIZE 1024\n0 0 0\n"), "1D"));
  CHECK(Has(Refused("TITLE \"Shaper\"\nLUT_1D_SIZE 2\nLUT_3D_SIZE 2\n"), "1D"));
  CHECK(Has(Refused("LUT_3D_SIZE 129\n"), "129") && Has(Refused("LUT_3D_SIZE 1\n"), "2 to 65"));
  CHECK(Has(Refused("LUT_3D_SIZE many\n"), "line 1") && Has(Refused("LUT_3D_SIZE 2.5\n"), "size") && Has(Refused("LUT_3D_SIZE 1e30\n"), "points"));
  CHECK(Has(Refused("0 0 0\n1 1 1\n"), "before its size"));
  CHECK(Has(Refused(""), "LUT_3D_SIZE") && Has(Refused("# only a comment\n"), "LUT_3D_SIZE"));
  CHECK(Has(Refused("PK\x03\x04 a picture\n"), "not a .cube"));
  std::string text = Cube(2, Same);
  CHECK(Has(Refused(text.substr(0, text.size() - 30)), "7 of its 8"));
  CHECK(Has(Refused(text + "0 0 0\n"), "more colours"));
  CHECK(Has(Refused("LUT_3D_SIZE 2\n0 0 0\n0 zero 0\n"), "line 3") && Has(Refused("LUT_3D_SIZE 2\n0 0\n"), "three numbers"));
  CHECK(Has(Refused("LUT_3D_SIZE 2\n0 0 0 0\n"), "three numbers") && Has(Refused("LUT_3D_SIZE 2\n1e99 0 0\n"), "three numbers"));
  CHECK(Has(Refused("DOMAIN_MAX 1 1\n" + text), "DOMAIN_MAX") && Has(Refused("DOMAIN_MIN 1 1 1\n" + text), "above"));
}

void ColoursBetweenThePoints() {
  // Its own points exactly.
  const auto curve = [](const float in[3], float out[3]) {
    out[0] = in[0] * in[0];
    out[1] = std::sqrt(in[1]) * (1 - 0.5f * in[0]);
    out[2] = in[2] * in[1];
  };
  const CubeLut lut = Read(Cube(9, curve));
  for (int i = 0; i < 9 * 9 * 9; i += 7) {
    const float in[3] = {static_cast<float>(i % 9) / 8, static_cast<float>(i / 9 % 9) / 8, static_cast<float>(i / 81) / 8};
    float colour[3] = {in[0], in[1], in[2]}, want[3];
    curve(in, want);
    ApplyLut(lut, 1, colour);
    for (int c = 0; c < 3; ++c) CHECK(Near(colour[c], want[c], 2e-5f));
  }
  // A plain one leaves every colour as it is, in each of the six ways round of the three numbers.
  const CubeLut plain = Read(Cube(5, Same));
  std::mt19937 random(7);
  std::uniform_real_distribution<float> any(0, 1);
  for (int i = 0; i < 4000; ++i) {
    const float in[3] = {any(random), any(random), any(random)};
    float colour[3] = {in[0], in[1], in[2]};
    ApplyLut(plain, 1, colour);
    for (int c = 0; c < 3; ++c) CHECK(Near(colour[c], in[c]));
  }
  // Greys that are grey at its points are grey between them, whatever its colours do.
  const CubeLut grey = Read(Cube(3, [](const float in[3], float out[3]) {
    const bool same = in[0] == in[1] && in[1] == in[2];
    out[0] = same ? in[0] * in[0] : 1;
    out[1] = same ? in[0] * in[0] : 0;
    out[2] = same ? in[0] * in[0] : 0.5f;
  }));
  for (float v = 0; v <= 1; v += 0.031f) {
    float colour[3] = {v, v, v};
    ApplyLut(grey, 1, colour);
    CHECK(Near(colour[0], colour[1]) && Near(colour[1], colour[2]));
  }
}

void StrengthAndTheEnds() {
  const CubeLut lut = Read(Cube(2, Swapped));
  float colour[3] = {0.25f, 0.5f, 0.75f};
  ApplyLut(lut, 0, colour);
  CHECK(colour[0] == 0.25f);
  ApplyLut(lut, 0.5f, colour);
  CHECK(Near(colour[0], 0.5f) && Near(colour[1], 0.5f) && Near(colour[2], 0.5f));
  float over[3] = {0.25f, 0.5f, 0.75f};
  ApplyLut(lut, 9, over);
  CHECK(Near(over[0], 0.75f) && Near(over[2], 0.25f));
  // Past what it is made for a colour takes the nearest it has; a table past white is held to what a picture can be.
  const CubeLut narrow = Read(Cube(3, [](const float in[3], float out[3]) {
    for (int i = 0; i < 3; ++i) out[i] = in[i] * 2;
  }, "DOMAIN_MIN 0.25 0.25 0.25\nDOMAIN_MAX 0.75 0.75 0.75\n", 0.25f, 0.75f));
  float low[3] = {0, 0.25f, 0.4f}, high[3] = {1, 0.9f, 0.3f};
  ApplyLut(narrow, 1, low);
  CHECK(Near(low[0], 0.5f) && Near(low[1], 0.5f) && Near(low[2], 0.8f));
  ApplyLut(narrow, 1, high);
  CHECK(high[0] == 1 && high[1] == 1 && Near(high[2], 0.6f));
  const LutScale scale = ScaleOf(narrow);
  CHECK(scale.low[0] == 0.25f && Near(scale.per[0], 4));
  // As the card has it: the colours, and the scale beside the first corner's.
  const std::vector<float> points = LutPoints(narrow);
  CHECK(points.size() == 27 * 4 && points[0] == 0.5f && points[3] == 0.25f && Near(points[(1 + 3) * 4 + 3], 4) && Near(points[(1 + 9) * 4 + 3], 4));
  CHECK(LutPoints(CubeLut()).empty());
}

void TheFilmKeepsItsName() {
  CHECK(IsLutName("Warm evening.cube") && IsLutName("a.CUBE") && IsLutName("K\xC3\xB6ln.cube"));
  for (const char* name : {"", ".cube", "warm.png", "..\\warm.cube", "a/b.cube", "C:warm.cube", "..cube", "warm.cube\n", "wa?rm.cube"}) CHECK(!IsLutName(name));
  CHECK(!IsLutName(std::string(300, 'a') + ".cube"));
  Film film = GameFilm(), back;
  film.look.lut = "Warm evening.cube";
  CHECK(FilmFromText(FilmToText(film), &back, nullptr) && back.look.lut == film.look.lut);
  std::string text = FilmToText(film);
  text.replace(text.find("Warm evening"), 12, "../../secret");
  CHECK(FilmFromText(text, &back, nullptr) && back.look.lut.empty());

  // Chosen it is an edit; the page's other values, which are none, leave it.
  Document doc(GameFilm());
  doc.EditFilm("LUT")->look.lut = "Warm evening.cube";
  FilmLook page;
  page.kept = true;
  page.set = {{"contrast", 20.0f}};
  CHECK(doc.SetLook(page) && doc.film().look.lut == "Warm evening.cube" && !doc.SetLook(page));
  CHECK(doc.Undo() && doc.film().look.lut.empty() && doc.film().look.set == page.set);
  CHECK(doc.Redo() && doc.film().look.lut == "Warm evening.cube" && doc.film().look.set == page.set);
}

}  // namespace

int main() {
  EverySizeIsRead();
  TheFormatAsProgramsWriteIt();
  WhatIsWrongIsSaid();
  ColoursBetweenThePoints();
  StrengthAndTheEnds();
  TheFilmKeepsItsName();
  return test::Finish("cube_lut_tests");
}
