#pragma once

// Describes the arguments of a tool, by hand.
//
// One description serves two purposes: it is written out as the JSON Schema the model
// reads, and the port checks the arguments of every call against it before the tool
// runs. So what the schema promises is what the tool function gets.
//
//   Schema::object()
//       .required("storey", "Storey to place the wall on, e.g. EG", Schema::string())
//       .required("length_mm", "Wall length in millimetres", Schema::number().exclusive_min(0))
//       .required("material", "Material of the wall", Schema::one_of({"Brick", "Timber"}))
//       .optional("layer", "CAD layer to put the wall on", Schema::string());

#include <cstddef>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "plainport/json.h"

namespace plainport {

class Schema {
 public:
  // ---- types ----
  static Schema string();
  static Schema number();
  static Schema integer();
  static Schema boolean();
  /// A string that must be one of `values`.
  static Schema one_of(std::initializer_list<std::string> values);
  static Schema array(Schema items);
  /// An object without members; add them with required() and optional().
  /// Members that were not declared are rejected.
  static Schema object();

  // ---- members of an object ----
  // Every member needs a description: it is what the model reads. An empty one throws
  // std::invalid_argument, as does a name used twice.
  Schema& required(std::string name, std::string description, Schema type);
  /// A member the caller may leave out or send as null.
  Schema& optional(std::string name, std::string description, Schema type);

  // ---- constraints; each throws std::logic_error on a type it does not apply to ----
  Schema& min(double value);            ///< number/integer: value >= min
  Schema& max(double value);            ///< number/integer: value <= max
  Schema& exclusive_min(double value);  ///< number/integer: value > min
  Schema& exclusive_max(double value);  ///< number/integer: value < max
  Schema& min_length(std::size_t n);    ///< string: at least n bytes
  Schema& pattern(std::string regex);   ///< string: must match this ECMAScript regex
  Schema& min_items(std::size_t n);     ///< array
  Schema& max_items(std::size_t n);     ///< array

  bool is_object() const { return kind_ == Kind::Object; }

  /// The JSON Schema text.
  std::string to_json() const;

  /// Checks `value` against this schema. Returns nothing if it fits, otherwise a
  /// message that names the field, e.g. "'openings[0].width_mm' must be greater than 0, got -5".
  std::optional<std::string> check(const json::Value& value) const;

 private:
  enum class Kind { String, Number, Integer, Boolean, Enum, Array, Object };
  struct Member;

  explicit Schema(Kind kind);

  Schema& add(std::string name, std::string description, Schema type, bool required);
  void require_kind(bool ok, const char* constraint) const;
  void write(json::Writer& out, const std::string* description) const;
  std::optional<std::string> check(const json::Value& value, const std::string& path) const;

  Kind kind_;
  std::optional<double> min_, max_, exclusive_min_, exclusive_max_;
  std::optional<std::size_t> min_length_, min_items_, max_items_;
  std::optional<std::string> pattern_;
  std::vector<std::string> values_;  // Enum
  std::vector<Schema> items_;        // Array: exactly one entry
  std::vector<Member> members_;      // Object
};

struct Schema::Member {
  std::string name;
  std::string description;
  Schema type;
  bool required;
};

}  // namespace plainport
