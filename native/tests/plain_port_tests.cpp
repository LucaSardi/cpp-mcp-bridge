// plainport::Schema and plainport::Port.

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <regex>
#include <stdexcept>
#include <string>
#include <thread>

#include <plainport/port.h>

using Catch::Matchers::ContainsSubstring;
using plainport::Schema;
using toolport::InvokeStatus;
namespace json = plainport::json;

namespace {

Schema wall_schema() {
  return Schema::object()
      .required("storey", "Storey to place the wall on", Schema::string().min_length(1))
      .required("material", "Material of the wall", Schema::one_of({"Brick", "Timber"}))
      .required("length_mm", "Wall length in millimetres", Schema::number().exclusive_min(0))
      .required("openings", "Openings; may be empty",
                Schema::array(Schema::object()
                                  .required("width_mm", "Opening width in millimetres",
                                            Schema::number().exclusive_min(0))
                                  .optional("label", "Label shown in plans", Schema::string()))
                    .max_items(2))
      .optional("count", "How many walls to add", Schema::integer().min(1).max(10))
      .optional("id", "Id to give the wall", Schema::string().pattern("^W-[0-9]{3}$"))
      .optional("draft", "Mark the wall as a draft", Schema::boolean());
}

/// The message the schema gives for these arguments, or "" if they fit.
std::string problem(const Schema& schema, std::string_view args_json) {
  std::string error;
  const auto value = json::parse(args_json, error);
  REQUIRE(value.has_value());
  return schema.check(*value).value_or("");
}

const char* const kValid = R"({"storey":"EG","material":"Brick","length_mm":3000,"openings":[{"width_mm":900}]})";

toolport::ToolInfo info(std::string name) {
  return {.name = std::move(name), .title = {}, .description = "A tool.", .annotations = {}};
}

}  // namespace

TEST_CASE("schema: JSON Schema text") {
  const Schema schema = Schema::object()
                            .required("storey", "Storey, e.g. \"EG\"", Schema::string().min_length(1))
                            .required("material", "Material", Schema::one_of({"Brick", "Timber"}))
                            .required("sizes", "Sizes in mm", Schema::array(Schema::number().exclusive_min(0)).min_items(1))
                            .optional("count", "How many", Schema::integer().min(1).max(10))
                            .optional("id", "Wall id", Schema::string().pattern("^W-[0-9]{3}$"));

  CHECK(schema.to_json() ==
        R"({"type":"object","properties":{)"
        R"("storey":{"type":"string","description":"Storey, e.g. \"EG\"","minLength":1},)"
        R"("material":{"type":"string","description":"Material","enum":["Brick","Timber"]},)"
        R"("sizes":{"type":"array","description":"Sizes in mm","minItems":1,"items":{"type":"number","exclusiveMinimum":0}},)"
        R"("count":{"type":"integer","description":"How many","minimum":1,"maximum":10},)"
        R"("id":{"type":"string","description":"Wall id","pattern":"^W-[0-9]{3}$"}},)"
        R"("required":["storey","material","sizes"],"additionalProperties":false})");

  // Without required members there is no "required" list.
  CHECK(Schema::object().optional("x", "X", Schema::boolean()).to_json() ==
        R"({"type":"object","properties":{"x":{"type":"boolean","description":"X"}},"additionalProperties":false})");
}

TEST_CASE("schema: every member needs a name and a description, once") {
  CHECK_THROWS_AS(Schema::object().required("x", "", Schema::string()), std::invalid_argument);
  CHECK_THROWS_AS(Schema::object().required("", "X", Schema::string()), std::invalid_argument);
  CHECK_THROWS_AS(Schema::object().required("x", "X", Schema::string()).optional("x", "X again", Schema::string()),
                  std::invalid_argument);
}

TEST_CASE("schema: constraints only apply to their type") {
  CHECK_THROWS_AS(Schema::string().min(1), std::logic_error);
  CHECK_THROWS_AS(Schema::number().min_length(1), std::logic_error);
  CHECK_THROWS_AS(Schema::number().min_items(1), std::logic_error);
  CHECK_THROWS_AS(Schema::string().required("x", "X", Schema::string()), std::logic_error);
  CHECK_THROWS_AS(Schema::string().pattern("("), std::regex_error);  // caught at registration
  CHECK_THROWS_AS(Schema::one_of({}), std::invalid_argument);
}

TEST_CASE("schema: accepts what fits") {
  const Schema schema = wall_schema();
  CHECK(problem(schema, kValid) == "");
  CHECK(problem(schema, R"({"storey":"EG","material":"Timber","length_mm":0.5,"openings":[],
                            "count":10,"id":"W-007","draft":false})") == "");
  // An optional member may be null; it then counts as left out.
  CHECK(problem(schema, R"({"storey":"EG","material":"Brick","length_mm":1,"openings":[],"count":null})") == "");
}

TEST_CASE("schema: messages name the field and the value") {
  const Schema schema = wall_schema();
  const auto with = [&](const std::string& replace, const std::string& by) {
    std::string args = kValid;
    args.replace(args.find(replace), replace.size(), by);
    return problem(schema, args);
  };

  CHECK(problem(schema, "[]") == "The arguments must be an object, got an array");
  CHECK(with(R"("storey":"EG",)", "") == "Missing required field 'storey'");
  CHECK(with(R"("storey":"EG")", R"("storey":null)") == "'storey' must be a string, got null");
  CHECK(with(R"("storey":"EG")", R"("storey":"EG","floor":1)") == "Unknown field 'floor'");
  CHECK(with(R"("EG")", "5") == "'storey' must be a string, got 5");
  CHECK(with(R"("EG")", R"("")") == R"('storey' must be a non-empty string, got "")");
  CHECK(with(R"("Brick")", R"("Steel")") == R"('material' must be one of Brick, Timber, got "Steel")");
  CHECK(with("3000", "-5") == "'length_mm' must be greater than 0, got -5");
  CHECK(with("3000", "0") == "'length_mm' must be greater than 0, got 0");
  CHECK(with("3000", R"("3000")") == R"('length_mm' must be a number, got "3000")");
  CHECK(with(R"([{"width_mm":900}])", "{}") == "'openings' must be an array, got an object");

  // Inside lists and nested objects.
  CHECK(with("900", "0") == "'openings[0].width_mm' must be greater than 0, got 0");
  CHECK(with(R"({"width_mm":900})", R"({"width_mm":900},{})") == "Missing required field 'openings[1].width_mm'");
  CHECK(with(R"({"width_mm":900})", R"({"width_mm":900,"colour":"red"})") == "Unknown field 'openings[0].colour'");
  CHECK(with(R"({"width_mm":900})", R"({"width_mm":1},{"width_mm":1},{"width_mm":1})") ==
        "'openings' must have at most 2 item(s), got 3");

  // Optional members are still checked when given.
  CHECK(with("3000", R"(3000,"count":2.5)") == "'count' must be an integer, got 2.5");
  CHECK(with("3000", R"(3000,"count":0)") == "'count' must be at least 1, got 0");
  CHECK(with("3000", R"(3000,"count":11)") == "'count' must be at most 10, got 11");
  CHECK(with("3000", R"(3000,"id":"wall 1")") == R"('id' must be of the form ^W-[0-9]{3}$, got "wall 1")");
  CHECK(with("3000", R"(3000,"draft":"yes")") == R"('draft' must be true or false, got "yes")");
}

TEST_CASE("port: registration") {
  plainport::Port port;
  const auto echo = [](const json::Value&) -> toolport::ToolResult<std::string> { return std::string("{}"); };

  port.add(info("b"), Schema::object(), echo);
  port.add(info("a"), Schema::object().required("x", "X", Schema::integer()), echo);

  CHECK(port.names() == std::vector<std::string>{"a", "b"});
  CHECK(port.contains("a"));
  CHECK_FALSE(port.contains("c"));

  const auto tools = port.list_tools();
  REQUIRE(tools.size() == 2);
  CHECK(tools[0].info.name == "a");
  CHECK_THAT(tools[0].inputSchemaJson, ContainsSubstring(R"("x":{"type":"integer","description":"X"})"));
  CHECK_FALSE(tools[0].outputSchemaJson.has_value());  // the plain port has no output schema

  CHECK_THROWS_AS(port.add(info("a"), Schema::object(), echo), std::invalid_argument);         // taken
  CHECK_THROWS_AS(port.add(info(""), Schema::object(), echo), std::invalid_argument);          // no name
  CHECK_THROWS_AS(port.add(info("c"), Schema::string(), echo), std::invalid_argument);         // not an object
  CHECK_THROWS_AS(port.add(info("c"), Schema::object(), plainport::Handler{}), std::invalid_argument);
}

TEST_CASE("port: invoke passes validated arguments and returns the tool's JSON") {
  plainport::Port port;
  port.add(info("double_it"), Schema::object().required("n", "Number to double", Schema::number()),
           [](const json::Value& args) -> toolport::ToolResult<std::string> {
             json::Writer out;
             out.begin_object().member("result", args["n"].as_number() * 2).end_object();
             return out.str();
           });

  auto ok = port.invoke("double_it", R"({"n":21})");
  CHECK(ok.status == InvokeStatus::Ok);
  CHECK(ok.json == R"({"result":42})");

  auto bad_type = port.invoke("double_it", R"({"n":"21"})");
  CHECK(bad_type.status == InvokeStatus::InvalidArguments);
  CHECK(bad_type.error.code == "invalid_arguments");
  CHECK(bad_type.error.message == R"('n' must be a number, got "21")");

  auto not_json = port.invoke("double_it", R"({"n":)");
  CHECK(not_json.status == InvokeStatus::InvalidArguments);
  CHECK_THAT(not_json.error.message, ContainsSubstring("Unexpected end of text"));

  auto no_args = port.invoke("double_it", "");  // treated as {}
  CHECK(no_args.error.message == "Missing required field 'n'");

  auto unknown = port.invoke("nope", "{}");
  CHECK(unknown.status == InvokeStatus::UnknownTool);
  CHECK(unknown.error.code == "unknown_tool");
}

TEST_CASE("port: failures, exceptions and bad output") {
  plainport::Port port;
  const Schema none = Schema::object();
  port.add(info("fails"), none, [](const json::Value&) -> toolport::ToolResult<std::string> {
    return toolport::failure("No wall with id 'W-042'", "not_found");
  });
  port.add(info("fails_silently"), none,
           [](const json::Value&) -> toolport::ToolResult<std::string> { return toolport::failure(""); });
  port.add(info("throws_tool_error"), none, [](const json::Value&) -> toolport::ToolResult<std::string> {
    throw toolport::ToolError("Model is read-only", "read_only");
  });
  port.add(info("throws"), none, [](const json::Value&) -> toolport::ToolResult<std::string> {
    throw std::runtime_error("disk full");
  });
  port.add(info("reads_wrong_type"), none, [](const json::Value& args) -> toolport::ToolResult<std::string> {
    return args["missing"].as_string();  // a bug in the tool
  });
  port.add(info("returns_garbage"), none,
           [](const json::Value&) -> toolport::ToolResult<std::string> { return std::string(R"({"id":)"); });
  port.add(info("returns_array"), none,
           [](const json::Value&) -> toolport::ToolResult<std::string> { return std::string("[1]"); });

  auto failed = port.invoke("fails", "{}");
  CHECK(failed.status == InvokeStatus::ToolFailed);
  CHECK(failed.error.message == "No wall with id 'W-042'");
  CHECK(failed.error.code == "not_found");
  CHECK(failed.json.empty());

  auto silent = port.invoke("fails_silently", "{}");
  CHECK(silent.status == InvokeStatus::ToolFailed);
  CHECK(silent.error.code == "tool_failed");
  CHECK_FALSE(silent.error.message.empty());

  auto tool_error = port.invoke("throws_tool_error", "{}");
  CHECK(tool_error.status == InvokeStatus::ToolFailed);
  CHECK(tool_error.error.code == "read_only");

  auto thrown = port.invoke("throws", "{}");
  CHECK(thrown.status == InvokeStatus::InternalError);
  CHECK(thrown.error.message == "disk full");
  CHECK(thrown.error.code == "internal_error");

  CHECK(port.invoke("reads_wrong_type", "{}").status == InvokeStatus::InternalError);

  // A result written by hand can be wrong; the port does not pass that on.
  auto garbage = port.invoke("returns_garbage", "{}");
  CHECK(garbage.status == InvokeStatus::InternalError);
  CHECK_THAT(garbage.error.message, ContainsSubstring("did not return a JSON object"));
  CHECK(port.invoke("returns_array", "{}").status == InvokeStatus::InternalError);
}

TEST_CASE("port: dispatcher runs the tool, validation happens before it") {
  plainport::Port port;
  std::thread::id tool_thread;
  port.add(info("where"), Schema::object().optional("x", "X", Schema::integer()),
           [&](const json::Value&) -> toolport::ToolResult<std::string> {
             tool_thread = std::this_thread::get_id();
             return std::string("{}");
           });

  int dispatched = 0;
  std::thread::id worker_id;
  port.set_dispatcher([&](const std::function<void()>& work) {
    ++dispatched;
    std::thread worker([&] {
      worker_id = std::this_thread::get_id();
      work();
    });
    worker.join();
  });

  CHECK(port.invoke("where", "{}").status == InvokeStatus::Ok);
  CHECK(dispatched == 1);
  CHECK(tool_thread == worker_id);
  CHECK(tool_thread != std::this_thread::get_id());

  CHECK(port.invoke("where", R"({"x":"no"})").status == InvokeStatus::InvalidArguments);
  CHECK(dispatched == 1);  // invalid arguments never reach the dispatcher

  port.set_dispatcher([](const std::function<void()>&) { /* forgets to call work */ });
  CHECK(port.invoke("where", "{}").status == InvokeStatus::InternalError);

  port.set_dispatcher({});
  CHECK(port.invoke("where", "{}").status == InvokeStatus::Ok);
  CHECK(tool_thread == std::this_thread::get_id());
}
