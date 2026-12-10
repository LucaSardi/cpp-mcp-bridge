#include "plainport/json.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace plainport::json {

// ---- Value -------------------------------------------------------------------------

namespace {

[[noreturn]] void wrong_type(const char* expected) {
  throw std::logic_error(std::string("JSON value is not ") + expected);
}

const Value& null_value() {
  static const Value value;
  return value;
}

}  // namespace

bool Value::as_bool() const {
  if (const bool* v = std::get_if<bool>(&data_)) return *v;
  wrong_type("a boolean");
}

double Value::as_number() const {
  if (const double* v = std::get_if<double>(&data_)) return *v;
  wrong_type("a number");
}

int Value::as_int() const {
  const double number = as_number();
  if (number != std::floor(number) || number < std::numeric_limits<int>::min() ||
      number > std::numeric_limits<int>::max()) {
    wrong_type("an integer");
  }
  return static_cast<int>(number);
}

const std::string& Value::as_string() const {
  if (const std::string* v = std::get_if<std::string>(&data_)) return *v;
  wrong_type("a string");
}

const Value::Array& Value::items() const {
  if (const Array* v = std::get_if<Array>(&data_)) return *v;
  wrong_type("an array");
}

const Value::Object& Value::members() const {
  if (const Object* v = std::get_if<Object>(&data_)) return *v;
  wrong_type("an object");
}

const Value* Value::find(std::string_view key) const {
  if (const Object* object = std::get_if<Object>(&data_)) {
    for (const Member& member : *object) {
      if (member.first == key) return &member.second;
    }
  }
  return nullptr;
}

bool Value::has(std::string_view key) const {
  const Value* value = find(key);
  return value != nullptr && !value->is_null();
}

const Value& Value::operator[](std::string_view key) const {
  const Value* value = find(key);
  return value != nullptr ? *value : null_value();
}

// ---- Reader ------------------------------------------------------------------------

namespace {

constexpr int kMaxDepth = 64;

/// Recursive-descent parser over the text. Stops at the first error.
class Parser {
 public:
  explicit Parser(std::string_view text) : text_(text) {}

  std::optional<Value> run(std::string& error) {
    skip_whitespace();
    std::optional<Value> value = parse_value(0);
    if (value) {
      skip_whitespace();
      if (pos_ != text_.size()) {
        value.reset();
        fail("Unexpected text after the JSON value");
      }
    }
    if (!value) {
      error = error_ + " at offset " + std::to_string(error_pos_);
    }
    return value;
  }

 private:
  std::nullopt_t fail(const char* message) {
    if (error_.empty()) {  // keep the first, innermost error
      error_ = message;
      error_pos_ = pos_;
    }
    return std::nullopt;
  }

  bool at_end() const { return pos_ >= text_.size(); }
  char peek() const { return text_[pos_]; }

  void skip_whitespace() {
    while (!at_end() && (peek() == ' ' || peek() == '\t' || peek() == '\n' || peek() == '\r')) {
      ++pos_;
    }
  }

  bool consume(std::string_view literal) {
    if (text_.substr(pos_, literal.size()) != literal) return false;
    pos_ += literal.size();
    return true;
  }

  std::optional<Value> parse_value(int depth) {
    if (at_end()) return fail("Unexpected end of text");
    switch (peek()) {
      case '{':
        return parse_object(depth);
      case '[':
        return parse_array(depth);
      case '"': {
        std::optional<std::string> text = parse_string();
        if (!text) return std::nullopt;
        return Value(std::move(*text));
      }
      case 't':
        if (consume("true")) return Value(true);
        return fail("Invalid literal");
      case 'f':
        if (consume("false")) return Value(false);
        return fail("Invalid literal");
      case 'n':
        if (consume("null")) return Value();
        return fail("Invalid literal");
      default:
        return parse_number();
    }
  }

  std::optional<Value> parse_object(int depth) {
    if (depth >= kMaxDepth) return fail("Nested too deeply");
    ++pos_;  // {
    Value::Object members;
    skip_whitespace();
    if (!at_end() && peek() == '}') {
      ++pos_;
      return Value(std::move(members));
    }
    while (true) {
      skip_whitespace();
      if (at_end() || peek() != '"') return fail("Expected a string as object key");
      const std::size_t key_pos = pos_;
      std::optional<std::string> key = parse_string();
      if (!key) return std::nullopt;
      for (const Value::Member& member : members) {
        if (member.first == *key) {
          pos_ = key_pos;
          return fail("Duplicate object key");
        }
      }
      skip_whitespace();
      if (at_end() || peek() != ':') return fail("Expected ':' after object key");
      ++pos_;
      skip_whitespace();
      std::optional<Value> value = parse_value(depth + 1);
      if (!value) return std::nullopt;
      members.emplace_back(std::move(*key), std::move(*value));
      skip_whitespace();
      if (at_end()) return fail("Unexpected end of text in object");
      if (peek() == ',') {
        ++pos_;
        continue;
      }
      if (peek() == '}') {
        ++pos_;
        return Value(std::move(members));
      }
      return fail("Expected ',' or '}' in object");
    }
  }

  std::optional<Value> parse_array(int depth) {
    if (depth >= kMaxDepth) return fail("Nested too deeply");
    ++pos_;  // [
    Value::Array items;
    skip_whitespace();
    if (!at_end() && peek() == ']') {
      ++pos_;
      return Value(std::move(items));
    }
    while (true) {
      skip_whitespace();
      std::optional<Value> value = parse_value(depth + 1);
      if (!value) return std::nullopt;
      items.push_back(std::move(*value));
      skip_whitespace();
      if (at_end()) return fail("Unexpected end of text in array");
      if (peek() == ',') {
        ++pos_;
        continue;
      }
      if (peek() == ']') {
        ++pos_;
        return Value(std::move(items));
      }
      return fail("Expected ',' or ']' in array");
    }
  }

  std::optional<Value> parse_number() {
    // Check the JSON grammar first; from_chars alone accepts more (e.g. "1.", "inf").
    const std::size_t start = pos_;
    const auto digits = [&] {
      const std::size_t first = pos_;
      while (!at_end() && peek() >= '0' && peek() <= '9') ++pos_;
      return pos_ > first;
    };
    if (!at_end() && peek() == '-') ++pos_;
    if (!at_end() && peek() == '0') {
      ++pos_;
    } else if (!digits()) {
      pos_ = start;
      return fail("Expected a JSON value");
    }
    if (!at_end() && peek() == '.') {
      ++pos_;
      if (!digits()) return fail("Expected digits after the decimal point");
    }
    if (!at_end() && (peek() == 'e' || peek() == 'E')) {
      ++pos_;
      if (!at_end() && (peek() == '+' || peek() == '-')) ++pos_;
      if (!digits()) return fail("Expected digits in the exponent");
    }
    double number = 0;
    const auto result = std::from_chars(text_.data() + start, text_.data() + pos_, number);
    if (result.ec != std::errc() || !std::isfinite(number)) {
      pos_ = start;
      return fail("Number out of range");
    }
    return Value(number);
  }

  std::optional<unsigned> parse_hex4() {
    if (text_.size() - pos_ < 4) {
      fail("Incomplete \\u escape");
      return std::nullopt;
    }
    unsigned code = 0;
    for (int i = 0; i < 4; ++i) {
      const char c = text_[pos_ + i];
      code <<= 4;
      if (c >= '0' && c <= '9') {
        code |= static_cast<unsigned>(c - '0');
      } else if (c >= 'a' && c <= 'f') {
        code |= static_cast<unsigned>(c - 'a' + 10);
      } else if (c >= 'A' && c <= 'F') {
        code |= static_cast<unsigned>(c - 'A' + 10);
      } else {
        fail("Invalid \\u escape");
        return std::nullopt;
      }
    }
    pos_ += 4;
    return code;
  }

  static void append_utf8(std::string& out, unsigned code) {
    if (code < 0x80) {
      out += static_cast<char>(code);
    } else if (code < 0x800) {
      out += static_cast<char>(0xC0 | (code >> 6));
      out += static_cast<char>(0x80 | (code & 0x3F));
    } else if (code < 0x10000) {
      out += static_cast<char>(0xE0 | (code >> 12));
      out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (code >> 18));
      out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (code & 0x3F));
    }
  }

  std::optional<std::string> parse_string() {
    ++pos_;  // opening quote
    std::string out;
    while (true) {
      if (at_end()) {
        fail("Unterminated string");
        return std::nullopt;
      }
      const char c = text_[pos_];
      if (c == '"') {
        ++pos_;
        return out;
      }
      if (static_cast<unsigned char>(c) < 0x20) {
        fail("Control character in string");
        return std::nullopt;
      }
      if (c != '\\') {
        out += c;  // UTF-8 bytes pass through unchanged
        ++pos_;
        continue;
      }
      ++pos_;  // backslash
      if (at_end()) {
        fail("Unterminated string");
        return std::nullopt;
      }
      const char escape = text_[pos_++];
      switch (escape) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          std::optional<unsigned> code = parse_hex4();
          if (!code) return std::nullopt;
          if (*code >= 0xD800 && *code <= 0xDBFF) {
            // First half of a surrogate pair: the second half must follow.
            if (!consume("\\u")) {
              fail("Unpaired surrogate in \\u escape");
              return std::nullopt;
            }
            std::optional<unsigned> low = parse_hex4();
            if (!low) return std::nullopt;
            if (*low < 0xDC00 || *low > 0xDFFF) {
              fail("Unpaired surrogate in \\u escape");
              return std::nullopt;
            }
            code = 0x10000 + ((*code - 0xD800) << 10) + (*low - 0xDC00);
          } else if (*code >= 0xDC00 && *code <= 0xDFFF) {
            fail("Unpaired surrogate in \\u escape");
            return std::nullopt;
          }
          append_utf8(out, *code);
          break;
        }
        default:
          --pos_;
          fail("Invalid escape in string");
          return std::nullopt;
      }
    }
  }

  std::string_view text_;
  std::size_t pos_ = 0;
  std::string error_;
  std::size_t error_pos_ = 0;
};

}  // namespace

std::optional<Value> parse(std::string_view text, std::string& error) {
  return Parser(text).run(error);
}

// ---- Writer ------------------------------------------------------------------------

std::string quote(std::string_view text) {
  static const char* const kHex = "0123456789abcdef";
  std::string out;
  out.reserve(text.size() + 2);
  out += '"';
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20) {
          out += "\\u00";
          out += kHex[(c >> 4) & 0xF];
          out += kHex[c & 0xF];
        } else {
          out += c;
        }
    }
  }
  out += '"';
  return out;
}

std::string number(double value) {
  if (!std::isfinite(value)) return "null";
  char buffer[32];
  const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
  return std::string(buffer, result.ptr);
}

void Writer::before_value() {
  if (after_key_) {
    after_key_ = false;
    return;
  }
  if (!has_items_.empty()) {
    if (has_items_.back()) out_ += ',';
    has_items_.back() = true;
  }
}

Writer& Writer::begin_object() {
  before_value();
  out_ += '{';
  has_items_.push_back(false);
  return *this;
}

Writer& Writer::end_object() {
  if (has_items_.empty() || after_key_) throw std::logic_error("json::Writer: end_object() does not match");
  has_items_.pop_back();
  out_ += '}';
  return *this;
}

Writer& Writer::begin_array() {
  before_value();
  out_ += '[';
  has_items_.push_back(false);
  return *this;
}

Writer& Writer::end_array() {
  if (has_items_.empty() || after_key_) throw std::logic_error("json::Writer: end_array() does not match");
  has_items_.pop_back();
  out_ += ']';
  return *this;
}

Writer& Writer::key(std::string_view name) {
  if (has_items_.empty() || after_key_) throw std::logic_error("json::Writer: key() outside an object");
  before_value();
  out_ += quote(name);
  out_ += ':';
  after_key_ = true;
  return *this;
}

Writer& Writer::value(std::string_view text) {
  before_value();
  out_ += quote(text);
  return *this;
}

Writer& Writer::value(bool flag) {
  before_value();
  out_ += flag ? "true" : "false";
  return *this;
}

Writer& Writer::value(double v) {
  before_value();
  out_ += number(v);
  return *this;
}

Writer& Writer::null() {
  before_value();
  out_ += "null";
  return *this;
}

Writer& Writer::raw(std::string_view json) {
  before_value();
  out_ += json;
  return *this;
}

const std::string& Writer::str() const {
  if (!has_items_.empty() || after_key_) throw std::logic_error("json::Writer: text is not complete");
  return out_;
}

}  // namespace plainport::json
