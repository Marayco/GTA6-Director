#include "core/json.h"

#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <memory>
#include <unordered_map>

namespace gta6d::json {
namespace {

// Arrays and objects inside one another: the outermost is the first level.
constexpr int kMaxDepth = 64;

// Every whole number up to this size (2^53) is a double exactly.
constexpr double kExactWhole = 9007199254740992.0;

// Below this many members an object is scanned linearly while parsing to avoid heap map setup.
constexpr size_t kLinearObjectLimit = 16;

// What a value of another type gives for its text, its items and its members.
const std::string kNoText;
const std::vector<Value> kNoItems;
const std::vector<std::pair<std::string, Value>> kNoMembers;

constexpr char kHexDigits[16] = {'0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f'};

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
bool IsDigit(char c) { return c >= '0' && c <= '9'; }
bool IsLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

int HexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void AppendUtf8(uint32_t code, std::string* out) {
  if (code < 0x80) {
    out->push_back(static_cast<char>(code));
  } else if (code < 0x800) {
    out->push_back(static_cast<char>(0xC0 | (code >> 6)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  } else if (code < 0x10000) {
    out->push_back(static_cast<char>(0xE0 | (code >> 12)));
    out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  } else {
    out->push_back(static_cast<char>(0xF0 | (code >> 18)));
    out->push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
    out->push_back(static_cast<char>(0x80 | (code & 0x3F)));
  }
}

void WriteString(std::string_view text, std::string* out) {
  out->push_back('"');
  size_t plain = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char u = static_cast<unsigned char>(text[i]);
    if (u >= 0x20 && text[i] != '"' && text[i] != '\\') continue;
    if (i > plain) out->append(text.data() + plain, i - plain);
    switch (text[i]) {
      case '"': out->append("\\\""); break;
      case '\\': out->append("\\\\"); break;
      case '\n': out->append("\\n"); break;
      case '\r': out->append("\\r"); break;
      case '\t': out->append("\\t"); break;
      case '\b': out->append("\\b"); break;
      case '\f': out->append("\\f"); break;
      default: {
        char escape[6] = {'\\', 'u', '0', '0', kHexDigits[(u >> 4) & 0xF], kHexDigits[u & 0xF]};
        out->append(escape, 6);
        break;
      }
    }
    plain = i + 1;
  }
  if (plain < text.size()) out->append(text.data() + plain, text.size() - plain);
  out->push_back('"');
}

void WriteNumber(double number, std::string* out) {
  if (!std::isfinite(number)) {
    out->append("null");
    return;
  }
  if (number == 0) {
    out->append(std::signbit(number) ? "-0" : "0");   // the sign of a zero is kept
    return;
  }
  char text[32];
  std::to_chars_result res{};
  if (std::floor(number) == number && std::fabs(number) <= kExactWhole) {
    res = std::to_chars(text, text + sizeof(text), static_cast<long long>(number));
  } else {
    res = std::to_chars(text, text + sizeof(text), number, std::chars_format::general, 9);
  }
  out->append(text, static_cast<size_t>(res.ptr - text));
}

// An array goes on one line when it holds numbers only, or nothing.
bool OnOneLine(const std::vector<Value>& entries) {
  for (const Value& item : entries) {
    if (!item.is_number()) return false;
  }
  return true;
}

void Indent(int depth, std::string* out) { out->append(static_cast<size_t>(depth) * 2, ' '); }

size_t EstimateSize(const Value& value, int depth) {
  switch (value.type()) {
    case Value::Type::Null: return 4;
    case Value::Type::Bool: return 5;
    case Value::Type::Number: return 10;
    case Value::Type::String: return value.as_string().size() + 2;
    case Value::Type::Array: {
      const std::vector<Value>& entries = value.items();
      if (entries.empty()) return 2;
      if (depth >= 4) return entries.size() * 12 + 4;
      size_t total = 4;
      for (const Value& item : entries) total += EstimateSize(item, depth + 1) + 2;
      return total;
    }
    case Value::Type::Object: {
      const std::vector<std::pair<std::string, Value>>& fields = value.members();
      if (fields.empty()) return 2;
      if (depth >= 4) return fields.size() * 24 + 4;
      size_t total = 4;
      for (const auto& [k, v] : fields) total += k.size() + EstimateSize(v, depth + 1) + 6;
      return total;
    }
  }
  return 4;
}

// Writes `value` from where the line has got to; the lines after its first are indented
// `depth` levels, its closing bracket too.
void WriteValue(const Value& value, int depth, std::string* out) {
  switch (value.type()) {
    case Value::Type::Null:
      out->append("null");
      return;
    case Value::Type::Bool:
      out->append(value.as_bool() ? "true" : "false");
      return;
    case Value::Type::Number:
      WriteNumber(value.as_number(), out);
      return;
    case Value::Type::String:
      WriteString(value.as_string(), out);
      return;
    case Value::Type::Array: {
      const std::vector<Value>& entries = value.items();
      if (OnOneLine(entries)) {
        out->push_back('[');
        for (size_t i = 0; i < entries.size(); ++i) {
          if (i > 0) out->append(", ");
          WriteNumber(entries[i].as_number(), out);
        }
        out->push_back(']');
        return;
      }
      out->append("[\n");
      for (size_t i = 0; i < entries.size(); ++i) {
        Indent(depth + 1, out);
        WriteValue(entries[i], depth + 1, out);
        out->append(i + 1 < entries.size() ? ",\n" : "\n");
      }
      Indent(depth, out);
      out->push_back(']');
      return;
    }
    case Value::Type::Object: {
      const std::vector<std::pair<std::string, Value>>& fields = value.members();
      if (fields.empty()) {
        out->append("{}");
        return;
      }
      out->append("{\n");
      for (size_t i = 0; i < fields.size(); ++i) {
        Indent(depth + 1, out);
        WriteString(fields[i].first, out);
        out->append(": ");
        WriteValue(fields[i].second, depth + 1, out);
        out->append(i + 1 < fields.size() ? ",\n" : "\n");
      }
      Indent(depth, out);
      out->push_back('}');
      return;
    }
  }
}

void WriteCompact(const Value& value, std::string* out) {
  switch (value.type()) {
    case Value::Type::Null:
      out->append("null");
      return;
    case Value::Type::Bool:
      out->append(value.as_bool() ? "true" : "false");
      return;
    case Value::Type::Number:
      WriteNumber(value.as_number(), out);
      return;
    case Value::Type::String:
      WriteString(value.as_string(), out);
      return;
    case Value::Type::Array: {
      const std::vector<Value>& entries = value.items();
      if (OnOneLine(entries)) {
        out->push_back('[');
        for (size_t i = 0; i < entries.size(); ++i) {
          if (i > 0) out->append(", ");
          WriteNumber(entries[i].as_number(), out);
        }
        out->push_back(']');
        return;
      }
      out->push_back('[');
      for (size_t i = 0; i < entries.size(); ++i) {
        if (i > 0) out->push_back(',');
        WriteCompact(entries[i], out);
      }
      out->push_back(']');
      return;
    }
    case Value::Type::Object: {
      const std::vector<std::pair<std::string, Value>>& fields = value.members();
      if (fields.empty()) {
        out->append("{}");
        return;
      }
      out->push_back('{');
      for (size_t i = 0; i < fields.size(); ++i) {
        if (i > 0) out->push_back(',');
        WriteString(fields[i].first, out);
        out->append(": ");
        WriteCompact(fields[i].second, out);
      }
      out->push_back('}');
      return;
    }
  }
}

}  // namespace

Value::Value() = default;

Value Value::Bool(bool b) {
  Value value;
  value.data_.emplace<bool>(b);
  return value;
}

Value Value::Number(double n) {
  Value value;
  value.data_.emplace<double>(n);
  return value;
}

Value Value::String(std::string s) {
  Value value;
  value.data_.emplace<std::string>(std::move(s));
  return value;
}

Value Value::Array() {
  Value value;
  value.data_.emplace<std::vector<Value>>();
  return value;
}

Value Value::Object() {
  Value value;
  value.data_.emplace<std::vector<std::pair<std::string, Value>>>();
  return value;
}

bool Value::as_bool(bool fallback) const {
  const bool* b = std::get_if<bool>(&data_);
  return b ? *b : fallback;
}

double Value::as_number(double fallback) const {
  const double* n = std::get_if<double>(&data_);
  return n ? *n : fallback;
}

int Value::as_int(int fallback) const {
  const double* n = std::get_if<double>(&data_);
  if (!n || !std::isfinite(*n)) return fallback;
  constexpr int kMost = std::numeric_limits<int>::max();
  constexpr int kLeast = std::numeric_limits<int>::min();
  const double rounded = std::round(*n);
  if (rounded >= static_cast<double>(kMost)) return kMost;
  if (rounded <= static_cast<double>(kLeast)) return kLeast;
  return static_cast<int>(rounded);
}

const std::string& Value::as_string() const {
  const std::string* s = std::get_if<std::string>(&data_);
  return s ? *s : kNoText;
}

const std::vector<Value>& Value::items() const {
  const auto* list = std::get_if<std::vector<Value>>(&data_);
  return list ? *list : kNoItems;
}

void Value::Push(Value v) {
  auto* list = std::get_if<std::vector<Value>>(&data_);
  if (!list) list = &data_.emplace<std::vector<Value>>();
  list->push_back(std::move(v));
}

const std::vector<std::pair<std::string, Value>>& Value::members() const {
  const auto* fields = std::get_if<std::vector<std::pair<std::string, Value>>>(&data_);
  return fields ? *fields : kNoMembers;
}

const Value* Value::Find(std::string_view key) const {
  const auto* fields = std::get_if<std::vector<std::pair<std::string, Value>>>(&data_);
  if (!fields) return nullptr;
  for (const std::pair<std::string, Value>& member : *fields) {
    if (member.first == key) return &member.second;
  }
  return nullptr;
}

Value& Value::Set(std::string key, Value v) {
  auto* fields = std::get_if<std::vector<std::pair<std::string, Value>>>(&data_);
  if (!fields) fields = &data_.emplace<std::vector<std::pair<std::string, Value>>>();
  for (std::pair<std::string, Value>& member : *fields) {
    if (member.first == key) {
      member.second = std::move(v);
      return member.second;
    }
  }
  fields->emplace_back(std::move(key), std::move(v));
  return fields->back().second;
}

// Reads one text into a value. A class of its own, and Value's friend, so that an object is
// filled in place and a name given twice in it is found at once, however many members it has.
class Reader {
 public:
  explicit Reader(std::string_view text) : text_(text) {}

  bool Read(Value* out) {
    // A byte order mark, which some editors put first, is not part of the text.
    if (text_.size() >= 3 && static_cast<unsigned char>(text_[0]) == 0xEF &&
        static_cast<unsigned char>(text_[1]) == 0xBB && static_cast<unsigned char>(text_[2]) == 0xBF) {
      start_ = 3;
      pos_ = 3;
    }
    if (!ReadValue(out, 0)) return false;
    SkipSpace();
    if (AtEnd()) return true;
    return Fail(pos_, At('/') ? "comments are not allowed in JSON" : "unexpected text after the value");
  }

  const std::string& error() const { return error_; }

 private:
  bool AtEnd() const { return pos_ >= text_.size(); }
  bool At(char c) const { return pos_ < text_.size() && text_[pos_] == c; }

  void SkipSpace() {
    while (pos_ < text_.size() && IsSpace(text_[pos_])) ++pos_;
  }

  // Fails at byte `at`, naming its line and its column. A column is a character: the bytes that
  // continue a UTF-8 character do not count.
  bool Fail(size_t at, const std::string& message) {
    const size_t end = at < text_.size() ? at : text_.size();
    size_t line = 1;
    size_t line_start = start_;
    for (size_t i = start_; i < end; ++i) {
      if (text_[i] == '\n') {
        ++line;
        line_start = i + 1;
      }
    }
    size_t column = 1;
    for (size_t i = line_start; i < end; ++i) {
      if ((static_cast<unsigned char>(text_[i]) & 0xC0) != 0x80) ++column;
    }
    error_ = "line " + std::to_string(line) + ", column " + std::to_string(column) + ": " + message;
    return false;
  }

  // Fails where the reader is, saying what should have been there.
  bool Expected(const char* what) {
    if (At('/')) return Fail(pos_, "comments are not allowed in JSON");
    return Fail(pos_, std::string(AtEnd() ? "unexpected end of text, expected " : "expected ") + what);
  }

  // True, having failed, when an array or object at `depth` would be one level too many.
  bool TooDeep(int depth) {
    if (depth <= kMaxDepth) return false;
    Fail(pos_, "arrays and objects nested deeper than " + std::to_string(kMaxDepth) + " levels");
    return true;
  }

  // `depth`: how many arrays and objects the value is inside.
  bool ReadValue(Value* out, int depth) {
    SkipSpace();
    if (AtEnd()) return Expected("a value");
    const char c = text_[pos_];
    if (c == '{') return ReadObject(out, depth + 1);
    if (c == '[') return ReadArray(out, depth + 1);
    if (c == '"') {
      std::string chars;
      if (!ReadString(&chars)) return false;
      *out = Value::String(std::move(chars));
      return true;
    }
    if (c == '-' || IsDigit(c)) return ReadNumber(out);
    if (IsLetter(c)) return ReadWord(out);
    return Expected("a value");
  }

  bool ReadArray(Value* out, int depth) {
    if (TooDeep(depth)) return false;
    ++pos_;  // the '['
    Value array = Value::Array();
    auto& items = std::get<std::vector<Value>>(array.data_);
    SkipSpace();
    if (At(']')) {
      ++pos_;
      *out = std::move(array);
      return true;
    }
    for (;;) {
      Value item;
      if (!ReadValue(&item, depth)) return false;
      items.push_back(std::move(item));
      SkipSpace();
      if (At(']')) {
        ++pos_;
        break;
      }
      if (!At(',')) return Expected("',' or ']'");
      const size_t comma = pos_++;
      SkipSpace();
      if (At(']')) return Fail(comma, "trailing comma");
    }
    *out = std::move(array);
    return true;
  }

  bool ReadObject(Value* out, int depth) {
    if (TooDeep(depth)) return false;
    ++pos_;  // the '{'
    Value object = Value::Object();
    auto& members = std::get<std::vector<std::pair<std::string, Value>>>(object.data_);
    // Allocated only for large objects so small objects avoid hash-map setup overhead.
    std::unique_ptr<std::unordered_map<std::string, size_t>> places;
    SkipSpace();
    if (At('}')) {
      ++pos_;
      *out = std::move(object);
      return true;
    }
    for (;;) {
      SkipSpace();
      if (!At('"')) return Expected("a member name in double quotes");
      std::string name;
      if (!ReadString(&name)) return false;
      SkipSpace();
      if (!At(':')) return Expected("':'");
      ++pos_;
      Value member;
      if (!ReadValue(&member, depth)) return false;
      // A name given twice: the later value wins, in the earlier one's place, as Set has it.
      if (!places && members.size() < kLinearObjectLimit) {
        bool replaced = false;
        for (auto& existing : members) {
          if (existing.first == name) {
            existing.second = std::move(member);
            replaced = true;
            break;
          }
        }
        if (!replaced) members.emplace_back(std::move(name), std::move(member));
      } else {
        if (!places) {
          places = std::make_unique<std::unordered_map<std::string, size_t>>();
          places->reserve(members.size() * 2);
          for (size_t i = 0; i < members.size(); ++i) places->emplace(members[i].first, i);
        }
        const auto known = places->find(name);
        if (known != places->end()) {
          members[known->second].second = std::move(member);
        } else {
          places->emplace(name, members.size());
          members.emplace_back(std::move(name), std::move(member));
        }
      }
      SkipSpace();
      if (At('}')) {
        ++pos_;
        break;
      }
      if (!At(',')) return Expected("',' or '}'");
      const size_t comma = pos_++;
      SkipSpace();
      if (At('}')) return Fail(comma, "trailing comma");
    }
    *out = std::move(object);
    return true;
  }

  // A string, from its opening quote where the reader is.
  bool ReadString(std::string* out) {
    const size_t open = pos_++;
    std::string chars;
    for (;;) {
      const size_t run = pos_;
      while (pos_ < text_.size()) {
        const unsigned char u = static_cast<unsigned char>(text_[pos_]);
        if (u < 0x20 || text_[pos_] == '"' || text_[pos_] == '\\') break;
        ++pos_;
      }
      if (pos_ > run) {
        if (chars.empty() && pos_ < text_.size() && text_[pos_] == '"') {
          chars.assign(text_.data() + run, pos_ - run);
          ++pos_;
          break;
        }
        chars.append(text_.data() + run, pos_ - run);
      }
      // A string ends on its own line: a line break in it means its closing quote is missing.
      if (AtEnd() || At('\n') || At('\r')) return Fail(open, "unterminated string");
      const char c = text_[pos_];
      if (c == '"') {
        ++pos_;
        break;
      }
      if (static_cast<unsigned char>(c) < 0x20) return Fail(pos_, "control character in a string");
      const size_t escape = pos_++;
      if (AtEnd()) return Fail(open, "unterminated string");
      const char kind = text_[pos_++];
      switch (kind) {
        case '"': chars.push_back('"'); break;
        case '\\': chars.push_back('\\'); break;
        case '/': chars.push_back('/'); break;
        case 'b': chars.push_back('\b'); break;
        case 'f': chars.push_back('\f'); break;
        case 'n': chars.push_back('\n'); break;
        case 'r': chars.push_back('\r'); break;
        case 't': chars.push_back('\t'); break;
        case 'u': {
          uint32_t code = 0;
          if (!ReadCodePoint(escape, &code)) return false;
          AppendUtf8(code, &chars);
          break;
        }
        default:
          return Fail(escape, "unknown escape");
      }
    }
    *out = std::move(chars);
    return true;
  }

  // The character of a \u escape whose backslash is at `escape`, read from just past its 'u'.
  // One past U+FFFF is two escapes in a row: a high surrogate, then a low one.
  bool ReadCodePoint(size_t escape, uint32_t* code) {
    uint32_t unit = 0;
    if (!ReadHex4(escape, &unit)) return false;
    if (unit >= 0xDC00 && unit <= 0xDFFF) return Fail(escape, "lone surrogate in a \\u escape");
    if (unit < 0xD800 || unit > 0xDBFF) {
      *code = unit;
      return true;
    }
    if (pos_ + 1 >= text_.size() || text_[pos_] != '\\' || text_[pos_ + 1] != 'u') {
      return Fail(escape, "lone surrogate in a \\u escape");
    }
    const size_t second = pos_;
    pos_ += 2;
    uint32_t low = 0;
    if (!ReadHex4(second, &low)) return false;
    if (low < 0xDC00 || low > 0xDFFF) return Fail(escape, "lone surrogate in a \\u escape");
    *code = 0x10000 + ((unit - 0xD800) << 10) + (low - 0xDC00);
    return true;
  }

  bool ReadHex4(size_t escape, uint32_t* unit) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; ++i) {
      const int digit = pos_ + i < text_.size() ? HexDigit(text_[pos_ + i]) : -1;
      if (digit < 0) return Fail(escape, "a \\u escape needs four hex digits");
      value = (value << 4) | static_cast<uint32_t>(digit);
    }
    pos_ += 4;
    *unit = value;
    return true;
  }

  bool ReadNumber(Value* out) {
    const size_t start = pos_;
    if (At('-')) ++pos_;
    if (AtEnd() || !IsDigit(text_[pos_])) return Expected("a digit");
    if (At('0') && pos_ + 1 < text_.size() && IsDigit(text_[pos_ + 1])) {
      return Fail(start, "number with a leading zero");
    }
    while (pos_ < text_.size() && IsDigit(text_[pos_])) ++pos_;
    if (At('.')) {
      ++pos_;
      if (AtEnd() || !IsDigit(text_[pos_])) return Expected("a digit after the decimal point");
      while (pos_ < text_.size() && IsDigit(text_[pos_])) ++pos_;
    }
    if (At('e') || At('E')) {
      ++pos_;
      if (At('+') || At('-')) ++pos_;
      if (AtEnd() || !IsDigit(text_[pos_])) return Expected("a digit in the exponent");
      while (pos_ < text_.size() && IsDigit(text_[pos_])) ++pos_;
    }
    // The text is a number by JSON's grammar now; from_chars turns it into a double with no allocation.
    const char* const first = text_.data() + start;
    const char* const last = text_.data() + pos_;
    double number = 0.0;
    const auto [ptr, ec] = std::from_chars(first, last, number);
    if (ptr != last) return Fail(start, "unreadable number");
    if (ec == std::errc::result_out_of_range) {
      // Distinguish overflow (refused) from subnormal underflow to +/-0 (accepted).
      const std::string digits(first, static_cast<size_t>(last - first));
      char* end = nullptr;
      number = std::strtod(digits.c_str(), &end);
      if (end != digits.c_str() + digits.size()) return Fail(start, "unreadable number");
      if (!std::isfinite(number)) return Fail(start, "number too large");
    } else if (ec != std::errc{}) {
      return Fail(start, "unreadable number");
    }
    if (!std::isfinite(number)) return Fail(start, "number too large");
    *out = Value::Number(number);
    return true;
  }

  // true, false or null. Any other word is not JSON, NaN and Infinity among them.
  bool ReadWord(Value* out) {
    const size_t start = pos_;
    while (pos_ < text_.size() && (IsLetter(text_[pos_]) || IsDigit(text_[pos_]) || text_[pos_] == '_')) ++pos_;
    const std::string_view word = text_.substr(start, pos_ - start);
    if (word == "true") {
      *out = Value::Bool(true);
    } else if (word == "false") {
      *out = Value::Bool(false);
    } else if (word == "null") {
      *out = Value();
    } else {
      return Fail(start, "'" + std::string(word) + "' is not a JSON value");
    }
    return true;
  }

  std::string_view text_;
  size_t start_ = 0;   // where the text begins: past a byte order mark
  size_t pos_ = 0;     // where the reader is
  std::string error_;
};

std::string Write(const Value& value) {
  std::string out;
  out.reserve(EstimateSize(value, 0) + 1);
  WriteValue(value, 0, &out);
  out.push_back('\n');
  return out;
}

std::string WriteLine(const Value& value) {
  std::string line;
  line.reserve(EstimateSize(value, 0));
  WriteCompact(value, &line);
  return line;
}

bool Parse(std::string_view text, Value* out, std::string* error) {
  Reader reader(text);
  Value value;
  if (!reader.Read(&value)) {
    if (error) *error = reader.error();
    return false;
  }
  if (out) *out = std::move(value);
  return true;
}

}  // namespace gta6d::json
