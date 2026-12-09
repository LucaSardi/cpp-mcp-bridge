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

namespace {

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

}  // namespace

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
    CHECK_THAT(r.json, ContainsSubstring("text"));
  }
  SECTION("missing required field") {
    auto r = port.invoke("echo", R"({"items":[]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK_THAT(r.json, ContainsSubstring("text"));
  }
  SECTION("unknown field") {
    auto r = port.invoke("echo", R"({"text":"a","items":[],"colour":"Red"})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK_THAT(r.json, ContainsSubstring("colour"));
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

TEST_CASE("tool errors, internal errors and unknown tools") {
  ToolPort port;
  struct Args {
    int mode;
  };
  struct Result {
    int ok;
  };
  port.add<Args, Result>({.name = "fail", .description = "Fails on purpose."},
                         [](const Args& a) -> Result {
                           if (a.mode == 1) throw toolport::ToolError("No model is open");
                           if (a.mode == 2) throw std::runtime_error("boom");
                           return {.ok = 1};
                         });

  auto tool_error = port.invoke("fail", R"({"mode":1})");
  CHECK(tool_error.status == InvokeStatus::ToolError);
  CHECK(tool_error.json == R"({"error":"No model is open"})");

  auto internal = port.invoke("fail", R"({"mode":2})");
  CHECK(internal.status == InvokeStatus::InternalError);
  CHECK(internal.json == R"({"error":"boom"})");

  auto unknown = port.invoke("nope", "{}");
  CHECK(unknown.status == InvokeStatus::UnknownTool);
  CHECK_THAT(unknown.json, ContainsSubstring("nope"));
}

TEST_CASE("error messages with quotes are valid JSON") {
  ToolPort port;
  struct Args {};
  struct Result {};
  port.add<Args, Result>({.name = "quote", .description = "x"}, [](const Args&) -> Result {
    throw toolport::ToolError(R"(Wall "A" not found)");
  });
  auto r = port.invoke("quote", "{}");
  CHECK(r.json == R"({"error":"Wall \"A\" not found"})");
}

TEST_CASE("empty argument text is treated as an empty object") {
  ToolPort port;
  struct Args {};
  struct Result {
    int n;
  };
  port.add<Args, Result>({.name = "noargs", .description = "x"},
                         [](const Args&) { return Result{.n = 7}; });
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

  auto tools = port.list_tools();
  CHECK_FALSE(tools[0].outputSchemaJson.has_value());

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
  struct Args {};
  struct Result {
    std::vector<std::string> names;
  };
  port.add<Args, Result>({.name = "spawn", .description = "Adds a tool."}, [&port](const Args&) {
    add_echo(port);
    port.remove("spawn");
    return Result{.names = port.names()};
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
  port.set_dispatcher([&](const std::function<std::string()>& work) {
    ++dispatched;
    return work();
  });
  port.invoke("echo", R"({"text":"a","items":[]})");
  port.invoke("echo", R"({"text":"a","items":[]})");
  CHECK(dispatched == 2);

  // Exceptions thrown by the tool pass through the dispatcher and are still mapped.
  port.add<EchoArgs, EchoResult>({.name = "throws", .description = "x"},
                                 [](const EchoArgs&) -> EchoResult { throw toolport::ToolError("nope"); });
  CHECK(port.invoke("throws", R"({"text":"a","items":[]})").status == InvokeStatus::ToolError);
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
