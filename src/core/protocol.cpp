#include "core/protocol.h"

#include <charconv>

namespace gta6d::protocol {
namespace {

bool IsSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

int HexDigit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

void AppendEscaped(std::string* out, std::string_view text) {
  static constexpr char kHex[] = "0123456789abcdef";
  size_t run_start = 0;
  for (size_t i = 0; i < text.size(); ++i) {
    const unsigned char c = static_cast<unsigned char>(text[i]);
    if (c >= 0x20 && c != '"' && c != '\\') continue;
    if (i > run_start) out->append(text.data() + run_start, i - run_start);
    switch (c) {
      case '"': out->append("\\\"", 2); break;
      case '\\': out->append("\\\\", 2); break;
      case '\n': out->append("\\n", 2); break;
      case '\r': out->append("\\r", 2); break;
      case '\t': out->append("\\t", 2); break;
      default: {
        const char esc[6] = {'\\', 'u', '0', '0', kHex[c >> 4], kHex[c & 0xFu]};
        out->append(esc, 6);
        break;
      }
    }
    run_start = i + 1;
  }
  if (run_start < text.size()) out->append(text.data() + run_start, text.size() - run_start);
}

}  // namespace

bool Tokenize(std::string_view line, std::vector<std::string>* out, std::string* error) {
  out->clear();
  size_t i = 0;
  while (i < line.size()) {
    while (i < line.size() && IsSpace(line[i])) ++i;
    if (i >= line.size()) break;
    std::string token;
    if (line[i] == '"') {
      ++i;
      bool closed = false;
      while (i < line.size()) {
        const char c = line[i++];
        if (c == '\\' && i < line.size() && (line[i] == '"' || line[i] == '\\')) {
          token.push_back(line[i++]);
        } else if (c == '"') {
          closed = true;
          break;
        } else {
          token.push_back(c);
        }
      }
      if (!closed) {
        out->clear();
        if (error) *error = "unterminated quote";
        return false;
      }
    } else {
      while (i < line.size() && !IsSpace(line[i])) token.push_back(line[i++]);
    }
    out->push_back(std::move(token));
  }
  return true;
}

bool ParseU64(std::string_view text, uint64_t* out) {
  if (text.empty()) return false;
  uint64_t value = 0;
  if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    if (text.size() - 2 > 16) return false;
    for (size_t i = 2; i < text.size(); ++i) {
      const int d = HexDigit(text[i]);
      if (d < 0) return false;
      value = (value << 4) | static_cast<uint64_t>(d);
    }
  } else {
    for (const char c : text) {
      if (c < '0' || c > '9') return false;
      const uint64_t d = static_cast<uint64_t>(c - '0');
      if (value > (UINT64_MAX - d) / 10) return false;
      value = value * 10 + d;
    }
  }
  *out = value;
  return true;
}

bool ParseAddress(std::string_view text, AddressExpr* out) {
  if (text.empty()) return false;
  AddressExpr result;
  const size_t plus = text.find('+');
  if (plus == std::string_view::npos) {
    if (ParseU64(text, &result.offset)) {
      *out = std::move(result);
      return true;
    }
    // Not a number: a bare module name. A leading digit would be a malformed number.
    if (text[0] >= '0' && text[0] <= '9') return false;
    result.module.assign(text);
    *out = std::move(result);
    return true;
  }
  if (plus == 0 || text.find('+', plus + 1) != std::string_view::npos) return false;
  if (!ParseU64(text.substr(plus + 1), &result.offset)) return false;
  result.module.assign(text.substr(0, plus));
  *out = std::move(result);
  return true;
}

bool ParseHexBytes(std::string_view text, std::vector<uint8_t>* out) {
  std::vector<uint8_t> bytes;
  size_t i = 0;
  while (i < text.size()) {
    if (IsSpace(text[i])) {
      ++i;
      continue;
    }
    if (i + 1 >= text.size()) return false;
    const int hi = HexDigit(text[i]);
    const int lo = HexDigit(text[i + 1]);
    if (hi < 0 || lo < 0) return false;
    bytes.push_back(static_cast<uint8_t>((hi << 4) | lo));
    i += 2;
  }
  if (bytes.empty()) return false;
  *out = std::move(bytes);
  return true;
}

std::string ToHex(const uint8_t* data, size_t size) {
  static const char kDigits[] = "0123456789abcdef";
  std::string out;
  if (!data) return out;
  out.resize(size * 2);
  for (size_t i = 0; i < size; ++i) {
    out[i * 2] = kDigits[data[i] >> 4];
    out[i * 2 + 1] = kDigits[data[i] & 0xF];
  }
  return out;
}

std::string Escape(std::string_view text) {
  std::string out;
  out.reserve(text.size() + 8);
  AppendEscaped(&out, text);
  return out;
}

void Reply::Key(std::string_view key) {
  if (body_.empty()) {
    body_.reserve(key.size() + 64);
    body_.push_back('{');
  } else {
    body_.push_back(',');
  }
  body_.push_back('"');
  body_.append(key);
  body_.append("\":", 2);
}

Reply& Reply::Bool(std::string_view key, bool value) {
  Key(key);
  if (value) body_.append("true", 4);
  else body_.append("false", 5);
  return *this;
}

Reply& Reply::U64(std::string_view key, uint64_t value) {
  Key(key);
  char buf[24];
  const auto [end, ec] = std::to_chars(buf, buf + sizeof(buf), value);
  (void)ec;
  body_.append(buf, static_cast<size_t>(end - buf));
  return *this;
}

Reply& Reply::Addr(std::string_view key, uint64_t value) {
  static constexpr char kUpperHex[] = "0123456789ABCDEF";
  char buf[22];
  char* p = buf + sizeof(buf);
  uint64_t v = value;
  do {
    *--p = kUpperHex[v & 0xFu];
    v >>= 4;
  } while (v != 0);
  *--p = 'x';
  *--p = '0';
  *--p = '"';
  Key(key);
  body_.append(p, static_cast<size_t>((buf + sizeof(buf)) - p));
  body_.push_back('"');
  return *this;
}

Reply& Reply::Str(std::string_view key, std::string_view value) {
  Key(key);
  body_.push_back('"');
  AppendEscaped(&body_, value);
  body_.push_back('"');
  return *this;
}

Reply& Reply::Raw(std::string_view key, std::string_view json) {
  Key(key);
  body_.append(json);
  return *this;
}

std::string Reply::Done() {
  if (body_.empty()) return "{}";
  body_.push_back('}');
  return std::move(body_);
}

std::string Reply::Done() const {
  if (body_.empty()) return "{}";
  std::string out;
  out.reserve(body_.size() + 1);
  out.append(body_);
  out.push_back('}');
  return out;
}

std::string Error(std::string_view message) {
  static constexpr std::string_view kPrefix = "{\"ok\":false,\"error\":\"";
  std::string out;
  out.reserve(kPrefix.size() + message.size() + 10);
  out.append(kPrefix);
  AppendEscaped(&out, message);
  out.append("\"}", 2);
  return out;
}

}  // namespace gta6d::protocol
