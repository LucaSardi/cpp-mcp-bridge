#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>

#include "app/app.hpp"
#include "app/building_model.hpp"
#include "app/wall_tools.hpp"

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;

namespace {

/// An application with the sample model open and all tools registered.
struct Fixture {
  app::App app;
  toolport::ToolPort port;

  Fixture() {
    app::register_wall_tools(port, app);
    app.open_model(app::BuildingModel::sample());
  }
};

const char* const kAddBrickWall =
    R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})";

}  // namespace

TEST_CASE("application registers all its tools at startup") {
  Fixture f;

  CHECK(f.port.names() == std::vector<std::string>{"add_wall", "count_walls_by_material",
                                                   "delete_wall", "get_walls"});

  auto tools = f.port.list_tools();
  const auto& get_walls = tools[3];
  CHECK(get_walls.info.title == "Get walls");
  CHECK(get_walls.info.annotations.readOnlyHint == true);
  const auto& delete_wall = tools[2];
  CHECK(delete_wall.info.annotations.destructiveHint == true);
}

TEST_CASE("get_walls filters and returns nested data") {
  Fixture f;

  auto r = f.port.invoke("get_walls", R"({"storeys":["OG1"]})");
  REQUIRE(r.status == InvokeStatus::Ok);
  CHECK_THAT(r.json, ContainsSubstring(R"("id":"W-003")"));
  CHECK_THAT(r.json, ContainsSubstring(R"("material":"Timber")"));
  CHECK_THAT(r.json, ContainsSubstring(R"("width_mm":1200.0)"));

  auto bricks = f.port.invoke("get_walls", R"({"storeys":[],"material":"Brick"})");
  CHECK_THAT(bricks.json, ContainsSubstring("W-001"));
  CHECK_THAT(bricks.json, !ContainsSubstring("W-002"));
}

TEST_CASE("add_wall and delete_wall change the model and report failures") {
  Fixture f;

  auto added = f.port.invoke("add_wall", kAddBrickWall);
  REQUIRE(added.status == InvokeStatus::Ok);
  CHECK(added.json == R"({"id":"W-004"})");

  auto too_wide = f.port.invoke(
      "add_wall",
      R"({"storey":"OG1","material":"Brick","length_mm":500,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})");
  CHECK(too_wide.status == InvokeStatus::ToolFailed);
  CHECK(too_wide.error.code == "opening_too_wide");

  auto negative = f.port.invoke(
      "add_wall", R"({"storey":"OG1","material":"Brick","length_mm":-1,"height_mm":2600,"openings":[]})");
  CHECK(negative.status == InvokeStatus::InvalidArguments);

  CHECK(f.port.invoke("delete_wall", R"({"id":"W-004"})").status == InvokeStatus::Ok);
  auto missing = f.port.invoke("delete_wall", R"({"id":"W-004"})");
  CHECK(missing.status == InvokeStatus::ToolFailed);
  CHECK(missing.error.code == "not_found");
  CHECK(missing.error.message == "No wall with id 'W-004'");
}

TEST_CASE("dynamic count tool") {
  Fixture f;

  CHECK(f.port.invoke("count_walls_by_material", "{}").json ==
        R"({"counts":{"Brick":1,"Concrete":1,"Timber":1}})");
  CHECK(f.port.invoke("count_walls_by_material", R"({"storey":"EG"})").json ==
        R"({"counts":{"Brick":1,"Concrete":1}})");
  auto bad = f.port.invoke("count_walls_by_material", R"({"storey":5})");
  CHECK(bad.status == InvokeStatus::ToolFailed);
  CHECK(bad.error.code == "invalid_storey");
}

TEST_CASE("tools work on the model that is open at the time of the call") {
  Fixture f;
  const auto first = f.app.model();

  // The application replaces the model after the tools were registered.
  const auto second = std::make_shared<app::BuildingModel>();
  f.app.open_model(second);

  CHECK(f.port.invoke("get_walls", R"({"storeys":[]})").json == R"({"walls":[]})");
  CHECK(f.port.invoke("add_wall", kAddBrickWall).json == R"({"id":"W-001"})");
  CHECK(second->walls().size() == 1);
  CHECK(first->walls().size() == 3);  // the replaced model is untouched

  // Back to the first model: the same tools see its walls again.
  f.app.open_model(first);
  CHECK(f.port.invoke("count_walls_by_material", "{}").json ==
        R"({"counts":{"Brick":1,"Concrete":1,"Timber":1}})");
}

TEST_CASE("without an open model every tool fails with no_model") {
  Fixture f;
  f.app.close_model();

  for (const char* call : {"get_walls", "add_wall", "delete_wall", "count_walls_by_material"}) {
    const char* args = std::string_view(call) == "get_walls"     ? R"({"storeys":[]})"
                       : std::string_view(call) == "add_wall"    ? kAddBrickWall
                       : std::string_view(call) == "delete_wall" ? R"({"id":"W-001"})"
                                                                 : "{}";
    auto r = f.port.invoke(call, args);
    CHECK(r.status == InvokeStatus::ToolFailed);
    CHECK(r.error.code == "no_model");
    CHECK(r.error.message == "No model is open");
  }

  // Opening a model again makes the same tools work, without registering anything.
  f.app.open_model(app::BuildingModel::sample());
  CHECK(f.port.invoke("get_walls", R"({"storeys":[]})").status == InvokeStatus::Ok);
}

TEST_CASE("non-ASCII text survives the round trip (UTF-8)") {
  Fixture f;

  auto added = f.port.invoke(
      "add_wall",
      R"({"storey":"Dachgeschoß","material":"Timber","length_mm":2000,"height_mm":2400,"openings":[],"layer":"Wände_DG"})");
  REQUIRE(added.status == InvokeStatus::Ok);

  auto walls = f.port.invoke("get_walls", R"({"storeys":["Dachgeschoß"]})");
  CHECK_THAT(walls.json, ContainsSubstring(R"("storey":"Dachgeschoß")"));
  CHECK_THAT(walls.json, ContainsSubstring(R"("layer":"Wände_DG")"));
}

TEST_CASE("wall id pattern") {
  Fixture f;

  // An id of the wrong form never reaches the tool.
  auto bad_id = f.port.invoke("delete_wall", R"({"id":"wall 1"})");
  CHECK(bad_id.status == InvokeStatus::InvalidArguments);
  CHECK(f.port.invoke("delete_wall", R"({"id":"W-777"})").error.code == "not_found");
}