#include "core/hands.h"

#include <cctype>
#include <cstdlib>

namespace gta6d {
namespace {

std::string Trim(const std::string& text) {
  const size_t first = text.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string Lower(std::string text) {
  for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return text;
}

bool Number(const std::string& text, float* out) {
  if (text.empty()) return false;
  char* end = nullptr;
  const double value = std::strtod(text.c_str(), &end);
  if (!end || *end != 0 || !(value > -1e7 && value < 1e7)) return false;
  *out = static_cast<float>(value);
  return true;
}

bool Whole(const std::string& text, int* out) {
  float value = 0;
  if (!Number(text, &value) || value != static_cast<float>(static_cast<int>(value))) return false;
  *out = static_cast<int>(value);
  return true;
}

bool Button(const std::string& word, int* out) {
  const std::string name = Lower(word);
  if (name.empty() || name == "left") {
    *out = 0;
  } else if (name == "right") {
    *out = 1;
  } else if (name == "middle") {
    *out = 2;
  } else {
    return false;
  }
  return true;
}

// "Ctrl+Shift+K": the modifiers held, and the key.
bool Chord(const std::string& text, std::vector<int>* modifiers, int* key) {
  std::string rest = Trim(text);
  for (;;) {
    const size_t plus = rest.find('+');
    if (plus == std::string::npos || plus + 1 >= rest.size()) break;
    const std::string word = Lower(Trim(rest.substr(0, plus)));
    if (word == "ctrl" || word == "control") {
      modifiers->push_back(kHandCtrl);
    } else if (word == "shift") {
      modifiers->push_back(kHandShift);
    } else if (word == "alt") {
      modifiers->push_back(kHandAlt);
    } else {
      return false;
    }
    rest = Trim(rest.substr(plus + 1));
  }
  *key = HandKey(rest);
  return *key != 0;
}

}  // namespace

int HandKey(const std::string& name) {
  const std::string key = Lower(Trim(name));
  if (key.size() == 1) {
    const char c = key[0];
    if (c >= 'a' && c <= 'z') return 'A' + (c - 'a');
    if (c >= '0' && c <= '9') return c;
    return 0;
  }
  if (key.size() >= 2 && key[0] == 'f') {
    int number = 0;
    if (Whole(key.substr(1), &number) && number >= 1 && number <= 12) return 0x70 + number - 1;
  }
  struct Named {
    const char* name;
    int key;
  };
  static constexpr Named kNamed[] = {
      {"enter", 0x0D},  {"return", 0x0D},   {"escape", 0x1B},   {"esc", 0x1B},  {"tab", 0x09},      {"space", 0x20},
      {"backspace", 0x08}, {"delete", 0x2E}, {"del", 0x2E},     {"insert", 0x2D}, {"home", 0x24},   {"end", 0x23},
      {"pageup", 0x21}, {"pagedown", 0x22}, {"left", 0x25},     {"up", 0x26},   {"right", 0x27},    {"down", 0x28},
      {"ctrl", kHandCtrl}, {"shift", kHandShift}, {"alt", kHandAlt},
  };
  for (const Named& named : kNamed) {
    if (key == named.name) return named.key;
  }
  return 0;
}

bool ParseHands(const std::string& script, std::vector<HandStep>* steps, std::string* error) {
  steps->clear();
  const auto fail = [&](const std::string& why) {
    steps->clear();
    *error = why;
    return false;
  };
  const auto add = [&](HandStep::Kind kind, int n) {
    HandStep step;
    step.kind = kind;
    step.n = n;
    steps->push_back(step);
  };
  size_t from = 0;
  while (from <= script.size()) {
    size_t end = script.find(';', from);
    if (end == std::string::npos) end = script.size();
    // The text of `type` is the rest of its step as it stands, but for the blank after the word.
    const std::string raw = script.substr(from, end - from);
    from = end + 1;
    const std::string step = Trim(raw);
    if (step.empty()) continue;
    const size_t blank = step.find_first_of(" \t");
    const std::string verb = Lower(step.substr(0, blank));
    const std::string rest = blank == std::string::npos ? std::string() : Trim(step.substr(blank + 1));
    if (verb == "move" || verb == "at") {
      // "600,258" and "600 258" are the same place.
      size_t comma = rest.find(',');
      if (comma == std::string::npos) comma = rest.find_first_of(" \t");
      HandStep move;
      move.kind = verb == "move" ? HandStep::Kind::Move : HandStep::Kind::MoveClient;
      if (comma == std::string::npos || !Number(Trim(rest.substr(0, comma)), &move.x) ||
          !Number(Trim(rest.substr(comma + 1)), &move.y)) {
        return fail("'" + step + "': " + verb + " wants X,Y");
      }
      steps->push_back(move);
    } else if (verb == "down" || verb == "up" || verb == "click") {
      int button = 0;
      if (!Button(rest, &button)) return fail("'" + step + "': the button is left, right or middle");
      if (verb != "up") add(HandStep::Kind::Down, button);
      if (verb == "click") add(HandStep::Kind::Wait, 2);
      if (verb != "down") add(HandStep::Kind::Up, button);
    } else if (verb == "wait") {
      int frames = 1;
      if (!rest.empty() && (!Whole(rest, &frames) || frames < 1 || frames > 3600)) {
        return fail("'" + step + "': wait wants a number of frames, 1 to 3600");
      }
      add(HandStep::Kind::Wait, frames);
    } else if (verb == "wheel") {
      int notches = 0;
      if (!Whole(rest, &notches) || notches == 0 || notches < -100 || notches > 100) {
        return fail("'" + step + "': wheel wants a number of notches");
      }
      add(HandStep::Kind::Wheel, notches);
    } else if (verb == "key") {
      std::vector<int> modifiers;
      int key = 0;
      if (!Chord(rest, &modifiers, &key)) return fail("'" + step + "': no key of that name");
      for (const int modifier : modifiers) add(HandStep::Kind::KeyDown, modifier);
      add(HandStep::Kind::KeyDown, key);
      add(HandStep::Kind::KeyUp, key);
      for (size_t i = modifiers.size(); i-- > 0;) add(HandStep::Kind::KeyUp, modifiers[i]);
    } else if (verb == "hold" || verb == "release") {
      const int key = HandKey(rest);
      if (!key) return fail("'" + step + "': no key of that name");
      add(verb == "hold" ? HandStep::Kind::KeyDown : HandStep::Kind::KeyUp, key);
    } else if (verb == "type") {
      HandStep text;
      text.kind = HandStep::Kind::Text;
      text.text = blank == std::string::npos ? std::string() : step.substr(blank + 1);
      if (text.text.empty()) return fail("'" + step + "': type wants the text");
      steps->push_back(text);
    } else {
      return fail("'" + step + "': the steps are move, at, down, up, click, wait, wheel, key, hold, release and type");
    }
  }
  if (steps->empty()) return fail("an empty script");
  return true;
}

}  // namespace gta6d
