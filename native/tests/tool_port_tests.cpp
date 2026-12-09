#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <atomic>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <toolport/tool_port.hpp>

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;
using toolport::ToolPort;

// Named namespace on purpose: reflect-cpp needs types with linkage (clang rejects
// types from an anonymous namespace in its field-counting trick).
namespace tool_port_tests {

enum class Color { Red, Green };

struct Inner {
  rfl::Description<"A positive number", rfl::Validator<int, rfl::Minimum<1>>> count;
};

struct EchoArgs {
  rfl::Description<"Text to echo", std::string> text;
  std::optional<Color> color;
  std::vector<Inner> items;
};

struct EchoResult {
  std::string text;
  std::optional<Color> color;
  int total;
};

// Contract types used by single tests. Not local classes: reflect-cpp reads field
// names via compiler intrinsics, which not every compiler supports for local classes.
struct IdArgs {
  int id;
};
struct IdResult {
  int id;
};
struct NameResult {
  std::string name;
};
struct ModeArgs {
  int mode;
};
struct OkResult {
  int ok;
};
struct NoArgs {};
struct CountResult {
  int n;
};
struct NamesResult {
  std::vector<std::string> names;
};

EchoResult echo(const EchoArgs& args) {
  int total = 0;
  for (const auto& item : args.items) {
    total += item.count.value().value();
  }
  return {.text = args.text.value(), .color = args.color, .total = total};
}

void add_echo(ToolPort& port) {
  port.add<EchoArgs, EchoResult>(
      {.name = "echo",
       .title = "Echo",
       .description = "Echoes the input.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true}},
      echo);
}

}  // namespace tool_port_tests

using namespace tool_port_tests;

TEST_CASE("typed tool: JSON text -> struct -> struct -> JSON text") {
  ToolPort port;
  add_echo(port);

  auto r = port.invoke("echo", R"({"text":"hi","color":"Green","items":[{"count":2},{"count":3}]})");
  REQUIRE(r.status == InvokeStatus::Ok);
  CHECK(r.json == R"({"text":"hi","color":"Green","total":5})");
}

TEST_CASE("optional fields may be missing or null, and are omitted in the output") {
  ToolPort port;
  add_echo(port);

  auto missing = port.invoke("echo", R"({"text":"a","items":[]})");
  REQUIRE(missing.status == InvokeStatus::Ok);
  CHECK(missing.json == R"({"text":"a","total":0})");

  auto null = port.invoke("echo", R"({"text":"a","color":null,"items":[]})");
  CHECK(null.status == InvokeStatus::Ok);
}

TEST_CASE("invalid arguments are rejected with a readable message") {
  ToolPort port;
  add_echo(port);

  SECTION("wrong type") {
    auto r = port.invoke("echo", R"({"text":42,"items":[]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK(r.error.code == "invalid_arguments");
    CHECK_THAT(r.error.message, ContainsSubstring("text"));
    CHECK(r.json.empty());
  }
  SECTION("missing required field") {
    auto r = port.invoke("echo", R"({"items":[]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK(r.error.code == "invalid_arguments");
    CHECK_THAT(r.error.message, ContainsSubstring("text"));
    CHECK(r.json.empty());
  }
  SECTION("unknown field") {
    auto r = port.invoke("echo", R"({"text":"a","items":[],"colour":"Red"})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK_THAT(r.error.message, ContainsSubstring("colour"));
  }
  SECTION("validator in a nested array") {
    auto r = port.invoke("echo", R"({"text":"a","items":[{"count":0}]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
  }
  SECTION("unknown enum value") {
    auto r = port.invoke("echo", R"({"text":"a","items":[],"color":"Blue"})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
  }
  SECTION("not JSON at all") {
    auto r = port.invoke("echo", "not json");
    CHECK(r.status == InvokeStatus::InvalidArguments);
  }
}

TEST_CASE("generated schema carries types, descriptions, enums, validators and strictness") {
  ToolPort port;
  add_echo(port);

  auto tools = port.list_tools();
  REQUIRE(tools.size() == 1);
  const auto& schema = tools[0].inputSchemaJson;
  CHECK_THAT(schema, ContainsSubstring(R"("$ref":"#/$defs/)"));
  CHECK_THAT(schema, ContainsSubstring(R"("description":"Text to echo")"));
  CHECK_THAT(schema, ContainsSubstring(R"("enum":["Red","Green"])"));
  CHECK_THAT(schema, ContainsSubstring(R"("minimum":1)"));
  CHECK_THAT(schema, ContainsSubstring(R"("additionalProperties":false)"));
  CHECK_THAT(schema, ContainsSubstring(R"("required":["text","items"])"));
  REQUIRE(tools[0].outputSchemaJson.has_value());
  CHECK_THAT(*tools[0].outputSchemaJson, ContainsSubstring(R"("total")"));
}

TEST_CASE("metadata is passed through unchanged") {
  ToolPort port;
  port.add<EchoArgs, EchoResult>(
      {.name = "echo",
       .title = "Echo",
       .description = "Echoes the input.",
       .annotations = {.title = "Echo (annotation)",
                       .readOnlyHint = true,
                       .destructiveHint = false,
                       .idempotentHint = true,
                       .openWorldHint = false},
       .icons = {{.src = "https://example.com/echo.png", .mimeType = "image/png", .sizes = {"48x48"}}},
       .metaJson = R"({"com.example/team":"cad"})"},
      echo);

  const auto tool = port.list_tools().at(0);
  CHECK(tool.info.name == "echo");
  CHECK(tool.info.title == "Echo");
  CHECK(tool.info.annotations.title == "Echo (annotation)");
  CHECK(tool.info.annotations.readOnlyHint == true);
  CHECK(tool.info.annotations.destructiveHint == false);
  CHECK(tool.info.annotations.idempotentHint == true);
  CHECK(tool.info.annotations.openWorldHint == false);
  REQUIRE(tool.info.icons.size() == 1);
  CHECK(tool.info.icons[0].sizes == std::vector<std::string>{"48x48"});
  CHECK(tool.info.metaJson == R"({"com.example/team":"cad"})");
}

TEST_CASE("invalid metaJson is rejected at registration") {
  ToolPort port;
  auto register_bad = [&] {
    port.add<EchoArgs, EchoResult>({.name = "echo", .description = "x", .metaJson = "[1,2]"}, echo);
  };
  CHECK_THROWS_AS(register_bad(), std::invalid_argument);
  CHECK_FALSE(port.contains("echo"));
}

TEST_CASE("failure via ToolResult: message and code") {
  ToolPort port;
  port.add<IdArgs, IdResult>({.name = "find", .description = "x"},
                         [](const IdArgs& a) -> toolport::ToolResult<IdResult> {
                           if (a.id < 0) return toolport::failure("No such id", "not_found");
                           if (a.id == 0) return toolport::failure("Zero is not allowed");  // no code
                           return IdResult{.id = a.id};
                         });

  auto ok = port.invoke("find", R"({"id":3})");
  CHECK(ok.ok());
  CHECK(ok.json == R"({"id":3})");
  CHECK(ok.error.message.empty());

  auto failed = port.invoke("find", R"({"id":-1})");
  CHECK(failed.status == InvokeStatus::ToolFailed);
  CHECK(failed.json.empty());
  CHECK(failed.error.message == "No such id");
  CHECK(failed.error.code == "not_found");

  auto no_code = port.invoke("find", R"({"id":0})");
  CHECK(no_code.error.code == "tool_failed");
}

TEST_CASE("failure via success flag and out-parameters") {
  ToolPort port;
  port.add<IdArgs, NameResult>({.name = "lookup", .description = "x"},
                         [](const IdArgs& a, NameResult& out, toolport::ToolFailure& error) {
                           if (a.id == 1) {
                             out.name = "one";
                             return true;
                           }
                           if (a.id == 2) {
                             return false;  // no message given
                           }
                           error = {.message = "Unknown id", .code = "not_found"};
                           return false;
                         });

  CHECK(port.invoke("lookup", R"({"id":1})").json == R"({"name":"one"})");

  auto failed = port.invoke("lookup", R"({"id":9})");
  CHECK(failed.status == InvokeStatus::ToolFailed);
  CHECK(failed.error.message == "Unknown id");
  CHECK(failed.error.code == "not_found");

  auto silent = port.invoke("lookup", R"({"id":2})");
  CHECK(silent.error.message == "Tool 'lookup' failed without an error message");
  CHECK(silent.error.code == "tool_failed");
}

TEST_CASE("failure via thrown ToolError, other exceptions are internal errors") {
  ToolPort port;
  port.add<ModeArgs, OkResult>({.name = "fail", .description = "Fails on purpose."},
                         [](const ModeArgs& a) -> OkResult {
                           if (a.mode == 1) throw toolport::ToolError("No model is open", "model_closed");
                           if (a.mode == 2) throw toolport::ToolError(R"(Wall "A" not found)");
                           if (a.mode == 3) throw std::runtime_error("boom");
                           return {.ok = 1};
                         });

  auto tool_error = port.invoke("fail", R"({"mode":1})");
  CHECK(tool_error.status == InvokeStatus::ToolFailed);
  CHECK(tool_error.error.message == "No model is open");
  CHECK(tool_error.error.code == "model_closed");

  auto no_code = port.invoke("fail", R"({"mode":2})");
  CHECK(no_code.error.message == R"(Wall "A" not found)");
  CHECK(no_code.error.code == "tool_failed");

  auto internal = port.invoke("fail", R"({"mode":3})");
  CHECK(internal.status == InvokeStatus::InternalError);
  CHECK(internal.error.message == "boom");
  CHECK(internal.error.code == "internal_error");

  auto unknown = port.invoke("nope", "{}");
  CHECK(unknown.status == InvokeStatus::UnknownTool);
  CHECK(unknown.error.code == "unknown_tool");
  CHECK_THAT(unknown.error.message, ContainsSubstring("nope"));
}

TEST_CASE("empty argument text is treated as an empty object") {
  ToolPort port;
  port.add<NoArgs, CountResult>({.name = "noargs", .description = "x"},
                         [](const NoArgs&) { return CountResult{.n = 7}; });
  CHECK(port.invoke("noargs", "").json == R"({"n":7})");
}

TEST_CASE("dynamic tool: raw JSON in and out") {
  ToolPort port;
  port.add_dynamic({.name = "dyn", .description = "Dynamic."},
                   R"({"type":"object","properties":{"x":{"type":"integer"}}})", std::nullopt,
                   [](std::string_view args) { return std::string(R"({"got":)") + std::string(args) + "}"; });

  auto ok = port.invoke("dyn", R"({"x":1})");
  CHECK(ok.status == InvokeStatus::Ok);
  CHECK(ok.json == R"({"got":{"x":1}})");

  auto not_object = port.invoke("dyn", "[1]");
  CHECK(not_object.status == InvokeStatus::InvalidArguments);

  port.add_dynamic({.name = "dyn_fail", .description = "Fails."}, R"({"type":"object"})", std::nullopt,
                   [](std::string_view) -> toolport::ToolResult<std::string> {
                     return toolport::failure("Script error", "script_failed");
                   });
  auto failed = port.invoke("dyn_fail", "{}");
  CHECK(failed.status == InvokeStatus::ToolFailed);
  CHECK(failed.error.code == "script_failed");

  CHECK_FALSE(port.list_tools()[0].outputSchemaJson.has_value());

  CHECK_THROWS_AS(port.add_dynamic({.name = "bad", .description = "x"}, "not json", std::nullopt,
                                   [](std::string_view) { return std::string("{}"); }),
                  std::invalid_argument);
}

TEST_CASE("listeners are notified on every change, revision increases") {
  ToolPort port;
  int calls = 0;
  auto id = port.subscribe([&] { ++calls; });
  const auto r0 = port.revision();

  add_echo(port);
  CHECK(calls == 1);
  CHECK(port.revision() == r0 + 1);

  add_echo(port);  // replacing counts as a change
  CHECK(calls == 2);

  CHECK(port.remove("echo"));
  CHECK_FALSE(port.remove("echo"));
  CHECK(calls == 3);

  port.unsubscribe(id);
  add_echo(port);
  CHECK(calls == 3);
}

TEST_CASE("batched changes notify once, nested batches at the end of the outermost") {
  ToolPort port;
  int calls = 0;
  port.subscribe([&] { ++calls; });
  {
    auto outer = port.batch_changes();
    add_echo(port);
    {
      auto inner = port.batch_changes();
      port.remove("echo");
      add_echo(port);
    }
    CHECK(calls == 0);
  }
  CHECK(calls == 1);

  { auto empty = port.batch_changes(); }
  CHECK(calls == 1);  // nothing changed, no notification
}

TEST_CASE("a tool may change the tool set while it runs (no deadlock)") {
  ToolPort port;
  port.add<NoArgs, NamesResult>({.name = "spawn", .description = "Adds a tool."}, [&port](const NoArgs&) {
    add_echo(port);
    port.remove("spawn");
    return NamesResult{.names = port.names()};
  });

  int notifications = 0;
  port.subscribe([&] {
    ++notifications;
    (void)port.list_tools();  // listeners may read the port
  });

  auto r = port.invoke("spawn", "{}");
  CHECK(r.status == InvokeStatus::Ok);
  CHECK(r.json == R"({"names":["echo"]})");
  CHECK(notifications == 2);
}

TEST_CASE("dispatcher runs every tool call") {
  ToolPort port;
  add_echo(port);
  std::atomic<int> dispatched{0};
  port.set_dispatcher([&](const std::function<void()>& work) {
    ++dispatched;
    work();
  });
  port.invoke("echo", R"({"text":"a","items":[]})");
  port.invoke("echo", R"({"text":"a","items":[]})");
  CHECK(dispatched == 2);

  // Exceptions thrown by the tool pass through the dispatcher and are still mapped.
  port.add<EchoArgs, EchoResult>({.name = "throws", .description = "x"},
                                 [](const EchoArgs&) -> EchoResult { throw toolport::ToolError("nope"); });
  CHECK(port.invoke("throws", R"({"text":"a","items":[]})").status == InvokeStatus::ToolFailed);

  // A dispatcher that never runs the work is a programming error, reported as internal error.
  port.set_dispatcher([](const std::function<void()>&) {});
  CHECK(port.invoke("echo", R"({"text":"a","items":[]})").status == InvokeStatus::InternalError);
}

TEST_CASE("concurrent invokes and registrations") {
  ToolPort port;
  add_echo(port);
  std::atomic<int> ok{0};
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&] {
      for (int i = 0; i < 200; ++i) {
        if (port.invoke("echo", R"({"text":"a","items":[]})").status == InvokeStatus::Ok) ++ok;
      }
    });
  }
  threads.emplace_back([&] {
    for (int i = 0; i < 200; ++i) {
      port.add_dynamic({.name = "tmp", .description = "x"}, R"({"type":"object"})", std::nullopt,
                       [](std::string_view) { return std::string("{}"); });
      port.remove("tmp");
    }
  });
  for (auto& th : threads) th.join();
  CHECK(ok == 800);
}
