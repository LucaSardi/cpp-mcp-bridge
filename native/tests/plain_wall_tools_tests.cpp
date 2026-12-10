// The wall tools registered on plainport::Port (native/plain_app).

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>
#include <string>
#include <vector>

#include "app/app.h"
#include "app/building_model.h"
#include "app/wall_tools.h"
#include "plain_app/wall_tools.h"

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;

namespace {

/// An application with the sample model open and the plain wall tools registered.
struct PlainFixture {
  app::App app;
  plainport::Port port;

  PlainFixture() {
    plain_app::register_wall_tools(port, app);
    app.open_model(app::BuildingModel::sample());
  }
};

}  // namespace

TEST_CASE("plain wall tools: registration and hand-written schema") {
  PlainFixture f;

  CHECK(f.port.names() == std::vector<std::string>{"add_wall", "delete_wall", "get_walls"});

  const auto tools = f.port.list_tools();
  CHECK(tools[0].info.title == "Add wall");
  CHECK(tools[1].info.annotations.destructiveHint == true);
  CHECK(tools[2].info.annotations.readOnlyHint == true);

  const auto& schema = tools[0].inputSchemaJson;
  CHECK_THAT(schema, ContainsSubstring(R"("storey":{"type":"string","description":"Storey to place the wall on, e.g. EG","minLength":1})"));
  CHECK_THAT(schema, ContainsSubstring(R"("enum":["Concrete","Brick","Timber"])"));
  CHECK_THAT(schema, ContainsSubstring(R"("width_mm":{"type":"number","description":"Opening width in millimetres","exclusiveMinimum":0})"));
  CHECK_THAT(schema, ContainsSubstring(R"("required":["storey","material","length_mm","height_mm","openings"])"));
  CHECK_THAT(schema, ContainsSubstring(R"("additionalProperties":false)"));
}

TEST_CASE("plain wall tools: get_walls") {
  PlainFixture f;

  auto og1 = f.port.invoke("get_walls", R"({"storeys":["OG1"]})");
  REQUIRE(og1.status == InvokeStatus::Ok);
  CHECK(og1.json ==
        R"({"walls":[{"id":"W-003","storey":"OG1","material":"Timber","length_mm":4200,"height_mm":2600,)"
        R"("openings":[{"width_mm":1200,"height_mm":1400},{"width_mm":800,"height_mm":1400}]}]})");

  auto bricks = f.port.invoke("get_walls", R"({"storeys":[],"material":"Brick"})");
  CHECK_THAT(bricks.json, ContainsSubstring(R"("id":"W-001")"));
  CHECK_THAT(bricks.json, ContainsSubstring(R"("layer":"Walls_EG")"));  // optional field, written when set
  CHECK_THAT(bricks.json, !ContainsSubstring("W-002"));

  CHECK(f.port.invoke("get_walls", R"({"storeys":[],"material":null})").status == InvokeStatus::Ok);
  CHECK(f.port.invoke("get_walls", "{}").error.message == "Missing required field 'storeys'");
}

TEST_CASE("plain wall tools: add_wall and delete_wall change the model") {
  PlainFixture f;

  auto added = f.port.invoke(
      "add_wall",
      R"({"storey":"Dachgeschoß","material":"Brick","length_mm":3000,"height_mm":2600,)"
      R"("openings":[{"width_mm":900,"height_mm":2100}],"layer":"Wände \"neu\""})");
  REQUIRE(added.status == InvokeStatus::Ok);
  CHECK(added.json == R"({"id":"W-004"})");

  const auto walls = f.app.model()->walls();
  REQUIRE(walls.size() == 4);
  CHECK(walls[3].storey == "Dachgeschoß");
  CHECK(walls[3].material == app::Material::Brick);
  CHECK(walls[3].openings.size() == 1);
  CHECK(walls[3].layer == "Wände \"neu\"");

  // What was read is written back correctly escaped.
  CHECK_THAT(f.port.invoke("get_walls", R"({"storeys":["Dachgeschoß"]})").json,
             ContainsSubstring(R"("layer":"Wände \"neu\"")"));

  CHECK(f.port.invoke("delete_wall", R"({"id":"W-004"})").json == R"({"deleted_id":"W-004"})");
  CHECK(f.app.model()->walls().size() == 3);
}

TEST_CASE("plain wall tools: failures and rejected arguments") {
  PlainFixture f;

  auto too_wide = f.port.invoke(
      "add_wall",
      R"({"storey":"EG","material":"Brick","length_mm":500,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})");
  CHECK(too_wide.status == InvokeStatus::ToolFailed);
  CHECK(too_wide.error.code == "opening_too_wide");

  auto missing = f.port.invoke("delete_wall", R"({"id":"W-999"})");
  CHECK(missing.error.code == "not_found");
  CHECK(missing.error.message == "No wall with id 'W-999'");

  auto negative = f.port.invoke(
      "add_wall", R"({"storey":"EG","material":"Brick","length_mm":-5,"height_mm":2600,"openings":[]})");
  CHECK(negative.status == InvokeStatus::InvalidArguments);
  CHECK(negative.error.message == "'length_mm' must be greater than 0, got -5");

  CHECK(f.port.invoke("delete_wall", R"({"id":"wall 1"})").status == InvokeStatus::InvalidArguments);
  CHECK(f.app.model()->walls().size() == 3);  // nothing changed
}

TEST_CASE("plain wall tools: work on the model that is open at the time of the call") {
  PlainFixture f;

  f.app.open_model(std::make_shared<app::BuildingModel>());
  CHECK(f.port.invoke("get_walls", R"({"storeys":[]})").json == R"({"walls":[]})");

  f.app.close_model();
  auto closed = f.port.invoke("get_walls", R"({"storeys":[]})");
  CHECK(closed.status == InvokeStatus::ToolFailed);
  CHECK(closed.error.code == "no_model");
}

// The same three tools exist on both ports. A model should not be able to tell them
// apart by what they do; only the number format differs (5000 here, 5000.0 there).
TEST_CASE("plain and reflect-cpp wall tools behave the same") {
  PlainFixture plain;
  app::App app;
  toolport::ToolPort typed;
  app::register_wall_tools(typed, app);
  app.open_model(app::BuildingModel::sample());

  struct Call {
    const char* tool;
    const char* args;
  };
  const Call calls[] = {
      {"add_wall", R"({"storey":"EG","material":"Timber","length_mm":2500,"height_mm":2600,"openings":[]})"},
      {"add_wall", R"({"storey":"EG","material":"Timber","length_mm":100,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})"},
      {"add_wall", R"({"storey":"EG","material":"Steel","length_mm":2500,"height_mm":2600,"openings":[]})"},
      {"add_wall", R"({"storey":"EG","material":"Timber","length_mm":0,"height_mm":2600,"openings":[]})"},
      {"add_wall", R"({"storey":"EG","material":"Timber","length_mm":2500,"height_mm":2600})"},
      {"add_wall", R"({"storey":"EG","material":"Timber","length_mm":2500,"height_mm":2600,"openings":[],"extra":1})"},
      {"delete_wall", R"({"id":"W-002"})"},
      {"delete_wall", R"({"id":"W-002"})"},
      {"delete_wall", R"({"id":"2"})"},
      {"get_walls", R"({"storeys":["EG"]})"},
      {"get_walls", R"({"storeys":"EG"})"},
  };

  for (const Call& call : calls) {
    INFO(call.tool << " " << call.args);
    const auto a = plain.port.invoke(call.tool, call.args);
    const auto b = typed.invoke(call.tool, call.args);
    CHECK(a.status == b.status);
    CHECK(a.error.code == b.error.code);
  }

  const auto to_ids = [](const std::vector<app::WallData>& walls) {
    std::vector<std::string> ids;
    for (const auto& wall : walls) ids.push_back(wall.id);
    return ids;
  };
  CHECK(to_ids(plain.app.model()->walls()) == to_ids(app.model()->walls()));
}
