#include "plainport/schema.h"

#include <cmath>
#include <regex>
#include <stdexcept>
#include <utility>

namespace plainport {

// ---- building ----------------------------------------------------------------------

Schema::Schema(Kind kind) : kind_(kind) {}

Schema Schema::string() { return Schema(Kind::String); }
Schema Schema::number() { return Schema(Kind::Number); }
Schema Schema::integer() { return Schema(Kind::Integer); }
Schema Schema::boolean() { return Schema(Kind::Boolean); }
Schema Schema::object() { return Schema(Kind::Object); }

Schema Schema::one_of(std::initializer_list<std::string> values) {
  if (values.size() == 0) throw std::invalid_argument("Schema::one_of needs at least one value");
  Schema schema(Kind::Enum);
  schema.values_ = values;
  return schema;
}

Schema Schema::array(Schema items) {
  Schema schema(Kind::Array);
  schema.items_.push_back(std::move(items));
  return schema;
}

Schema& Schema::required(std::string name, std::string description, Schema type) {
  return add(std::move(name), std::move(description), std::move(type), true);
}

Schema& Schema::optional(std::string name, std::string description, Schema type) {
  return add(std::move(name), std::move(description), std::move(type), false);
}

Schema& Schema::add(std::string name, std::string description, Schema type, bool required) {
  require_kind(kind_ == Kind::Object, "members");
  if (name.empty()) throw std::invalid_argument("Schema: a member needs a name");
  if (description.empty()) {
    throw std::invalid_argument("Schema: member '" + name + "' needs a description");
  }
  for (const Member& member : members_) {
    if (member.name == name) throw std::invalid_argument("Schema: member '" + name + "' is declared twice");
  }
  members_.push_back(Member{std::move(name), std::move(description), std::move(type), required});
  return *this;
}

void Schema::require_kind(bool ok, const char* constraint) const {
  if (!ok) throw std::logic_error(std::string("Schema: ") + constraint + " does not apply to this type");
}

Schema& Schema::min(double value) {
  require_kind(kind_ == Kind::Number || kind_ == Kind::Integer, "min");
  min_ = value;
  return *this;
}

Schema& Schema::max(double value) {
  require_kind(kind_ == Kind::Number || kind_ == Kind::Integer, "max");
  max_ = value;
  return *this;
}

Schema& Schema::exclusive_min(double value) {
  require_kind(kind_ == Kind::Number || kind_ == Kind::Integer, "exclusive_min");
  exclusive_min_ = value;
  return *this;
}

Schema& Schema::exclusive_max(double value) {
  require_kind(kind_ == Kind::Number || kind_ == Kind::Integer, "exclusive_max");
  exclusive_max_ = value;
  return *this;
}

Schema& Schema::min_length(std::size_t n) {
  require_kind(kind_ == Kind::String, "min_length");
  min_length_ = n;
  return *this;
}

Schema& Schema::pattern(std::string regex) {
  require_kind(kind_ == Kind::String, "pattern");
  std::regex check(regex);  // throws std::regex_error now, not on the first call
  pattern_ = std::move(regex);
  return *this;
}

Schema& Schema::min_items(std::size_t n) {
  require_kind(kind_ == Kind::Array, "min_items");
  min_items_ = n;
  return *this;
}

Schema& Schema::max_items(std::size_t n) {
  require_kind(kind_ == Kind::Array, "max_items");
  max_items_ = n;
  return *this;
}

// ---- JSON Schema text --------------------------------------------------------------

std::string Schema::to_json() const {
  json::Writer out;
  write(out, nullptr);
  return out.str();
}

void Schema::write(json::Writer& out, const std::string* description) const {
  out.begin_object();
  switch (kind_) {
    case Kind::String:
    case Kind::Enum:
      out.member("type", "string");
      break;
    case Kind::Number:
      out.member("type", "number");
      break;
    case Kind::Integer:
      out.member("type", "integer");
      break;
    case Kind::Boolean:
      out.member("type", "boolean");
      break;
    case Kind::Array:
      out.member("type", "array");
      break;
    case Kind::Object:
      out.member("type", "object");
      break;
  }
  if (description != nullptr) out.member("description", *description);

  if (min_) out.member("minimum", *min_);
  if (max_) out.member("maximum", *max_);
  if (exclusive_min_) out.member("exclusiveMinimum", *exclusive_min_);
  if (exclusive_max_) out.member("exclusiveMaximum", *exclusive_max_);
  if (min_length_) out.member("minLength", *min_length_);
  if (pattern_) out.member("pattern", *pattern_);
  if (min_items_) out.member("minItems", *min_items_);
  if (max_items_) out.member("maxItems", *max_items_);

  if (kind_ == Kind::Enum) {
    out.key("enum").begin_array();
    for (const std::string& value : values_) out.value(value);
    out.end_array();
  }
  if (kind_ == Kind::Array) {
    out.key("items");
    items_.front().write(out, nullptr);
  }
  if (kind_ == Kind::Object) {
    out.key("properties").begin_object();
    bool any_required = false;
    for (const Member& member : members_) {
      out.key(member.name);
      member.type.write(out, &member.description);
      any_required = any_required || member.required;
    }
    out.end_object();
    if (any_required) {
      out.key("required").begin_array();
      for (const Member& member : members_) {
        if (member.required) out.value(member.name);
      }
      out.end_array();
    }
    out.member("additionalProperties", false);
  }
  out.end_object();
}

// ---- checking a value --------------------------------------------------------------

namespace {

/// How the value is named in a message: 'openings[0].width_mm', or "The arguments" at the root.
std::string subject(const std::string& path) {
  return path.empty() ? std::string("The arguments") : "'" + path + "'";
}

/// The value as the caller wrote it, for the "got ..." part of a message.
std::string shown(const json::Value& value) {
  switch (value.type()) {
    case json::Value::Type::Null: return "null";
    case json::Value::Type::Bool: return value.as_bool() ? "true" : "false";
    case json::Value::Type::Number: return json::number(value.as_number());
    case json::Value::Type::String: return json::quote(value.as_string());
    case json::Value::Type::Array: return "an array";
    case json::Value::Type::Object: return "an object";
  }
  return {};
}

}  // namespace

std::optional<std::string> Schema::check(const json::Value& value) const {
  return check(value, {});
}

std::optional<std::string> Schema::check(const json::Value& value, const std::string& path) const {
  const auto must_be = [&](const std::string& what) {
    return subject(path) + " must be " + what + ", got " + shown(value);
  };

  switch (kind_) {
    case Kind::Boolean:
      if (!value.is_bool()) return must_be("true or false");
      return std::nullopt;

    case Kind::Number:
    case Kind::Integer: {
      if (!value.is_number()) return must_be(kind_ == Kind::Integer ? "an integer" : "a number");
      const double number = value.as_number();
      if (kind_ == Kind::Integer && number != std::floor(number)) return must_be("an integer");
      if (min_ && number < *min_) return must_be("at least " + json::number(*min_));
      if (max_ && number > *max_) return must_be("at most " + json::number(*max_));
      if (exclusive_min_ && number <= *exclusive_min_) return must_be("greater than " + json::number(*exclusive_min_));
      if (exclusive_max_ && number >= *exclusive_max_) return must_be("less than " + json::number(*exclusive_max_));
      return std::nullopt;
    }

    case Kind::String: {
      if (!value.is_string()) return must_be("a string");
      const std::string& text = value.as_string();
      if (min_length_ && text.size() < *min_length_) {
        return *min_length_ == 1 ? must_be("a non-empty string")
                                 : must_be("at least " + std::to_string(*min_length_) + " characters long");
      }
      if (pattern_ && !std::regex_search(text, std::regex(*pattern_))) {
        return must_be("of the form " + *pattern_);
      }
      return std::nullopt;
    }

    case Kind::Enum: {
      std::string allowed;
      for (const std::string& candidate : values_) {
        if (value.is_string() && value.as_string() == candidate) return std::nullopt;
        allowed += (allowed.empty() ? "" : ", ") + candidate;
      }
      return must_be("one of " + allowed);
    }

    case Kind::Array: {
      if (!value.is_array()) return must_be("an array");
      const auto& items = value.items();
      if (min_items_ && items.size() < *min_items_) {
        return subject(path) + " must have at least " + std::to_string(*min_items_) + " item(s), got " +
               std::to_string(items.size());
      }
      if (max_items_ && items.size() > *max_items_) {
        return subject(path) + " must have at most " + std::to_string(*max_items_) + " item(s), got " +
               std::to_string(items.size());
      }
      for (std::size_t i = 0; i < items.size(); ++i) {
        if (auto error = items_.front().check(items[i], path + "[" + std::to_string(i) + "]")) return error;
      }
      return std::nullopt;
    }

    case Kind::Object: {
      if (!value.is_object()) return must_be("an object");
      const auto child = [&](const std::string& name) { return path.empty() ? name : path + "." + name; };
      for (const json::Value::Member& given : value.members()) {
        bool known = false;
        for (const Member& member : members_) known = known || member.name == given.first;
        if (!known) return "Unknown field '" + child(given.first) + "'";
      }
      for (const Member& member : members_) {
        const json::Value* member_value = value.find(member.name);
        if (member_value == nullptr || (member_value->is_null() && !member.required)) {
          if (member.required) return "Missing required field '" + child(member.name) + "'";
          continue;  // optional: left out or null
        }
        if (auto error = member.type.check(*member_value, child(member.name))) return error;
      }
      return std::nullopt;
    }
  }
  return std::nullopt;
}

}  // namespace plainport
