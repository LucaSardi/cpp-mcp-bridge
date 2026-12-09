#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include "app/building_model.hpp"
#include "app/wall_tools.hpp"

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;

TEST_CASE("application registers its read-only tools by default") {
  app::BuildingModel model;
  toolport::ToolPort port;
  app::register_wall_tools(port, model);

  CHECK(port.names() ==
        std::vector<std::string>{"count_walls_by_material", "get_walls", "set_edit_mode"});

  auto tools = port.list_tools();
  const auto& get_walls = tools[1];
  CHECK(get_walls.info.title == "Get walls");
  CHECK(get_walls.info.annotations.readOnlyHint == true);
}

TEST_CASE("get_walls filters and returns nested data") {
  app::BuildingModel model;
  toolport::ToolPort port;
  app::register_wall_tools(port, model);

  auto r = port.invoke("get_walls", R"({"storeys":["OG1"]})");
  REQUIRE(r.status == InvokeStatus::Ok);
  CHECK_THAT(r.json, ContainsSubstring(R"("id":"W-003")"));
  CHECK_THAT(r.json, ContainsSubstring(R"("material":"Timber")"));
  CHECK_THAT(r.json, ContainsSubstring(R"("width_mm":1200.0)"));

  auto bricks = port.invoke("get_walls", R"({"storeys":[],"material":"Brick"})");
  CHECK_THAT(bricks.json, ContainsSubstring("W-001"));
  CHECK_THAT(bricks.json, !ContainsSubstring("W-002"));
}

TEST_CASE("edit mode adds and removes tools at runtime") {
  app::BuildingModel model;
  toolport::ToolPort port;
  app::register_wall_tools(port, model);
  int changes = 0;
  port.subscribe([&] { ++changes; });

  auto on = port.invoke("set_edit_mode", R"({"enabled":true})");
  REQUIRE(on.status == InvokeStatus::Ok);
  CHECK_THAT(on.json, ContainsSubstring("add_wall"));
  CHECK(port.contains("add_wall"));
  CHECK(port.contains("delete_wall"));
  CHECK(changes == 1);  // both tools in one batch

  auto added = port.invoke(
      "add_wall",
      R"({"storey":"OG1","material":"Brick","length_mm":3000,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})");
  REQUIRE(added.status == InvokeStatus::Ok);
  CHECK(added.json == R"({"id":"W-004"})");

  auto too_wide = port.invoke(
      "add_wall",
      R"({"storey":"OG1","material":"Brick","length_mm":500,"height_mm":2600,"openings":[{"width_mm":900,"height_mm":2100}]})");
  CHECK(too_wide.status == InvokeStatus::ToolFailed);
  CHECK(too_wide.error.code == "opening_too_wide");

  auto negative = port.invoke(
      "add_wall", R"({"storey":"OG1","material":"Brick","length_mm":-1,"height_mm":2600,"openings":[]})");
  CHECK(negative.status == InvokeStatus::InvalidArguments);

  CHECK(port.invoke("delete_wall", R"({"id":"W-004"})").status == InvokeStatus::Ok);
  auto missing = port.invoke("delete_wall", R"({"id":"W-004"})");
  CHECK(missing.status == InvokeStatus::ToolFailed);
  CHECK(missing.error.code == "not_found");
  CHECK(missing.error.message == "No wall with id 'W-004'");

  port.invoke("set_edit_mode", R"({"enabled":false})");
  CHECK_FALSE(port.contains("add_wall"));
  CHECK(port.invoke("add_wall", "{}").status == InvokeStatus::UnknownTool);
}

TEST_CASE("dynamic count tool") {
  app::BuildingModel model;
  toolport::ToolPort port;
  app::register_wall_tools(port, model);

  CHECK(port.invoke("count_walls_by_material", "{}").json ==
        R"({"counts":{"Brick":1,"Concrete":1,"Timber":1}})");
  CHECK(port.invoke("count_walls_by_material", R"({"storey":"EG"})").json ==
        R"({"counts":{"Brick":1,"Concrete":1}})");
  auto bad = port.invoke("count_walls_by_material", R"({"storey":5})");
  CHECK(bad.status == InvokeStatus::ToolFailed);
  CHECK(bad.error.code == "invalid_storey");
}

TEST_CASE("non-ASCII text survives the round trip (UTF-8)") {
  app::BuildingModel model;
  toolport::ToolPort port;
  app::register_wall_tools(port, model, /*editing_enabled=*/true);

  auto added = port.invoke(
      "add_wall",
      R"({"storey":"Dachgeschoß","material":"Timber","length_mm":2000,"height_mm":2400,"openings":[],"layer":"Wände_DG"})");
  REQUIRE(added.status == InvokeStatus::Ok);

  auto walls = port.invoke("get_walls", R"({"storeys":["Dachgeschoß"]})");
  CHECK_THAT(walls.json, ContainsSubstring(R"("storey":"Dachgeschoß")"));
  CHECK_THAT(walls.json, ContainsSubstring(R"("layer":"Wände_DG")"));
}
