#pragma once

// The JSON handling of the plain port: a reader and a writer, standard library only.
//
// It covers what tool calls need and no more: parse the arguments object the client
// sent, and write the result object as text. Everything is UTF-8.

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace plainport::json {

/// A parsed JSON value. Objects keep the order of their members.
class Value {
 public:
  enum class Type { Null, Bool, Number, String, Array, Object };
  using Array = std::vector<Value>;
  using Member = std::pair<std::string, Value>;
  using Object = std::vector<Member>;

  Value() = default;  ///< null
  explicit Value(bool value) : data_(value) {}
  explicit Value(double value) : data_(value) {}
  explicit Value(std::string value) : data_(std::move(value)) {}
  explicit Value(Array items) : data_(std::move(items)) {}
  explicit Value(Object members) : data_(std::move(members)) {}

  Type type() const { return static_cast<Type>(data_.index()); }
  bool is_null() const { return type() == Type::Null; }
  bool is_bool() const { return type() == Type::Bool; }
  bool is_number() const { return type() == Type::Number; }
  bool is_string() const { return type() == Type::String; }
  bool is_array() const { return type() == Type::Array; }
  bool is_object() const { return type() == Type::Object; }

  // Typed access. Each throws std::logic_error if the value has another type: after the
  // port validated the arguments against the schema, that is a bug in the tool.
  bool as_bool() const;
  double as_number() const;
  int as_int() const;  ///< the number, which must be integral and fit an int
  const std::string& as_string() const;
  const Array& items() const;
  const Object& members() const;

  /// The member `key` of an object, or nullptr if this is no object or has no such member.
  const Value* find(std::string_view key) const;

  /// True if this is an object with a member `key` that is not null. Use it for optional
  /// arguments: a client may leave them out or send null, and both mean "not given".
  bool has(std::string_view key) const;

  /// The member `key`, or a null value if there is none. Never throws.
  const Value& operator[](std::string_view key) const;

 private:
  std::variant<std::monostate, bool, double, std::string, Array, Object> data_;
};

/// Parses a complete JSON text (RFC 8259). Returns nothing and sets `error` (with the
/// byte offset) if the text is not valid JSON, is nested deeper than 64 levels, or an
/// object has the same key twice.
std::optional<Value> parse(std::string_view text, std::string& error);

/// `text` as a JSON string literal, quotes included: quote("a\"b") -> "a\"b" with the
/// inner quote escaped. Control characters are escaped; UTF-8 passes through unchanged.
std::string quote(std::string_view text);

/// A number as JSON text, in the shortest form that reads back as the same value:
/// 5000, 0.1, 1e+30. Infinity and NaN, which JSON cannot express, become null.
std::string number(double value);

/// Builds JSON text piece by piece and takes care of commas and escaping.
///
///   json::Writer w;
///   w.begin_object();
///   w.member("id", "W-001");
///   w.key("openings").begin_array();
///   w.begin_object().member("width_mm", 900.0).end_object();
///   w.end_array();
///   w.end_object();
///   std::string text = w.str();   // {"id":"W-001","openings":[{"width_mm":900}]}
class Writer {
 public:
  Writer& begin_object();
  Writer& end_object();
  Writer& begin_array();
  Writer& end_array();

  /// The key of the next member; follow it with a value or a begin_...().
  Writer& key(std::string_view name);

  Writer& value(std::string_view text);
  Writer& value(const std::string& text) { return value(std::string_view(text)); }
  Writer& value(const char* text) { return value(std::string_view(text)); }
  Writer& value(bool flag);
  Writer& value(double number);
  template <class T>
    requires(std::is_integral_v<T> && !std::is_same_v<T, bool>)
  Writer& value(T number) {
    return raw(std::to_string(number));
  }
  Writer& null();

  /// Text that already is JSON, e.g. the output of another Writer.
  Writer& raw(std::string_view json);

  /// key(name) followed by value(v).
  template <class T>
  Writer& member(std::string_view name, const T& v) {
    key(name);
    return value(v);
  }

  /// The finished text. Throws std::logic_error if an object or array is still open.
  const std::string& str() const;

 private:
  void before_value();

  std::string out_;
  std::vector<bool> has_items_;  // one entry per open object/array
  bool after_key_ = false;
};

}  // namespace plainport::json
