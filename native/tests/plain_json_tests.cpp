// The hand-written JSON reader and writer of the plain port.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <limits>
#include <stdexcept>
#include <string>

#include <plainport/json.h>

using Catch::Matchers::ContainsSubstring;
namespace json = plainport::json;

namespace {

json::Value parsed(std::string_view text) {
  std::string error;
  auto value = json::parse(text, error);
  INFO(error);
  REQUIRE(value.has_value());
  return *value;
}

std::string error_of(std::string_view text) {
  std::string error;
  CHECK_FALSE(json::parse(text, error).has_value());
  return error;
}

}  // namespace

TEST_CASE("json: parses every kind of value") {
  const auto v = parsed(R"( {"s":"text","n":-12.5e1,"i":42,"t":true,"f":false,"z":null,"a":[1,[2],{}],"o":{"k":"v"}} )");

  REQUIRE(v.is_object());
  CHECK(v["s"].as_string() == "text");
  CHECK(v["n"].as_number() == -125.0);
  CHECK(v["i"].as_int() == 42);
  CHECK(v["t"].as_bool() == true);
  CHECK(v["f"].as_bool() == false);
  CHECK(v["z"].is_null());
  REQUIRE(v["a"].items().size() == 3);
  CHECK(v["a"].items()[1].items()[0].as_number() == 2);
  CHECK(v["a"].items()[2].members().empty());
  CHECK(v["o"]["k"].as_string() == "v");

  // Members keep their order.
  CHECK(v.members().front().first == "s");
  CHECK(v.members().back().first == "o");
}

TEST_CASE("json: optional members and wrong types") {
  const auto v = parsed(R"({"given":1,"nothing":null})");

  CHECK(v.has("given"));
  CHECK_FALSE(v.has("nothing"));  // null counts as not given
  CHECK_FALSE(v.has("absent"));
  CHECK(v.find("absent") == nullptr);
  CHECK(v["absent"].is_null());            // never throws
  CHECK(v["absent"]["deeper"].is_null());  // also on a non-object

  CHECK_THROWS_AS(v["given"].as_string(), std::logic_error);
  CHECK_THROWS_AS(v.items(), std::logic_error);
  CHECK_THROWS_AS(parsed("1.5").as_int(), std::logic_error);
}

TEST_CASE("json: string escapes and Unicode") {
  CHECK(parsed(R"("a\"b\\c\/d\n\t")").as_string() == "a\"b\\c/d\n\t");
  CHECK(parsed(R"("\u00e4\u20ac")").as_string() == "ä€");
  CHECK(parsed(R"("\ud83d\ude00")").as_string() == "😀");  // surrogate pair -> one code point
  CHECK(parsed(R"("Dachgeschoß")").as_string() == "Dachgeschoß");  // UTF-8 passes through

  CHECK_THAT(error_of(R"("\ud83d")"), ContainsSubstring("surrogate"));
  CHECK_THAT(error_of(R"("\ude00")"), ContainsSubstring("surrogate"));
  CHECK_THAT(error_of(R"("\x")"), ContainsSubstring("Invalid escape"));
  CHECK_THAT(error_of("\"line\nbreak\""), ContainsSubstring("Control character"));
  CHECK_THAT(error_of(R"("open)"), ContainsSubstring("Unterminated"));
}

TEST_CASE("json: numbers follow the JSON grammar") {
  CHECK(parsed("0").as_number() == 0);
  CHECK(parsed("-0.5").as_number() == -0.5);
  CHECK(parsed("1E3").as_number() == 1000);
  CHECK(parsed("2.5e-1").as_number() == 0.25);

  for (const char* bad : {"01", "1.", ".5", "+1", "1e", "0x10", "NaN", "Infinity", "-", "1e999"}) {
    INFO(bad);
    CHECK_FALSE(error_of(bad).empty());
  }
}

TEST_CASE("json: malformed text is rejected with a position") {
  CHECK_THAT(error_of(""), ContainsSubstring("Unexpected end"));
  CHECK_THAT(error_of("{} x"), ContainsSubstring("after the JSON value at offset 3"));
  CHECK_THAT(error_of(R"({"a":1,})"), ContainsSubstring("Expected a string as object key"));
  CHECK_THAT(error_of(R"({"a" 1})"), ContainsSubstring("Expected ':'"));
  CHECK_THAT(error_of("[1 2]"), ContainsSubstring("Expected ',' or ']'"));
  CHECK_THAT(error_of("[1,]"), ContainsSubstring("Expected a JSON value"));
  CHECK_THAT(error_of("tru"), ContainsSubstring("Invalid literal"));
  CHECK_THAT(error_of(R"({"a":1,"a":2})"), ContainsSubstring("Duplicate object key at offset 7"));
  CHECK_THAT(error_of(R"({'a':1})"), ContainsSubstring("Expected a string as object key"));
}

TEST_CASE("json: nesting is limited") {
  CHECK(parsed(std::string(64, '[') + std::string(64, ']')).is_array());
  CHECK_THAT(error_of(std::string(65, '[') + std::string(65, ']')), ContainsSubstring("Nested too deeply"));
  // Far beyond the limit: an error, not a stack overflow.
  CHECK_THAT(error_of(std::string(100000, '[')), ContainsSubstring("Nested too deeply"));
}

TEST_CASE("json: quote escapes what must be escaped") {
  CHECK(json::quote("plain") == R"("plain")");
  CHECK(json::quote("a\"b\\c") == R"("a\"b\\c")");
  CHECK(json::quote("line\nbreak\ttab") == R"("line\nbreak\ttab")");
  CHECK(json::quote(std::string("\x01\x1f", 2)) == R"("\u0001\u001f")");
  CHECK(json::quote("Wände €") == "\"Wände €\"");  // UTF-8 is not escaped
  CHECK(json::quote("") == R"("")");
}

TEST_CASE("json: numbers are written in the shortest exact form") {
  CHECK(json::number(5000) == "5000");
  CHECK(json::number(-0.5) == "-0.5");
  CHECK(json::number(0.1) == "0.1");
  CHECK(json::number(12.5) == "12.5");
  CHECK(json::number(std::numeric_limits<double>::infinity()) == "null");
  CHECK(json::number(std::numeric_limits<double>::quiet_NaN()) == "null");

  // What is written reads back as the same value.
  for (const double value : {1.0 / 3.0, 1e-7, 123456789.125, 1e300}) {
    CHECK(parsed(json::number(value)).as_number() == value);
  }
}

TEST_CASE("json: writer places commas and nests") {
  json::Writer w;
  w.begin_object();
  w.member("id", "W-001");
  w.member("length_mm", 4200.5);
  w.member("count", 3);
  w.member("ok", true);
  w.key("nothing").null();
  w.key("openings").begin_array();
  w.begin_object().member("width_mm", 900.0).end_object();
  w.begin_object().end_object();
  w.end_array();
  w.key("empty").begin_array().end_array();
  w.key("inner").raw(R"({"already":"json"})");
  w.end_object();

  CHECK(w.str() ==
        R"({"id":"W-001","length_mm":4200.5,"count":3,"ok":true,"nothing":null,)"
        R"("openings":[{"width_mm":900},{}],"empty":[],"inner":{"already":"json"}})");

  // And it is valid JSON for the reader.
  CHECK(parsed(w.str())["openings"].items().size() == 2);
}

TEST_CASE("json: writer reports misuse") {
  json::Writer open;
  open.begin_object();
  CHECK_THROWS_AS(open.str(), std::logic_error);  // not closed

  json::Writer no_object;
  CHECK_THROWS_AS(no_object.key("k"), std::logic_error);
  CHECK_THROWS_AS(no_object.end_array(), std::logic_error);

  json::Writer dangling;
  dangling.begin_object().key("k");
  CHECK_THROWS_AS(dangling.end_object(), std::logic_error);  // key without value
}

TEST_CASE("json: what the writer escapes the reader restores") {
  const std::string original = "Wände \"neu\"\\alt\n\tEnde \x01";
  json::Writer w;
  w.begin_object().member("text", original).end_object();
  CHECK(parsed(w.str())["text"].as_string() == original);
}
