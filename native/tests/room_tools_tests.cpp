#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <memory>

#include "app/app.hpp"
#include "app/building_model.hpp"
#include "app/room_tools.hpp"

using Catch::Matchers::ContainsSubstring;
using toolport::InvokeStatus;

namespace {

/// An application with the sample model open and the room tools registered.
struct Fixture {
  app::App app;
  toolport::ToolPort port;

  Fixture() {
    app::RoomTools(app).register_on(port);  // a temporary: the port keeps its own copy
    app.open_model(app::BuildingModel::sample());
  }
};

// Two rooms with shared defaults: nested objects, several lists per room, optional groups.
const char* const kAddTwoRooms = R"({
  "storey": "OG1",
  "defaults": {
    "ceiling_height_mm": 2600,
    "finishes": [{"surface": "Ceiling", "material": "Gypsum plaster", "thickness_mm": 12.5}]
  },
  "rooms": [
    {
      "name": "Bedroom",
      "usage": "Living",
      "outline": [{"x_mm": 0, "y_mm": 0}, {"x_mm": 4000, "y_mm": 0}, {"x_mm": 4000, "y_mm": 3500}, {"x_mm": 0, "y_mm": 3500}],
      "wall_ids": ["W-003"],
      "finishes": [{"surface": "Floor", "material": "Oak parquet", "thickness_mm": 15}],
      "fixtures": [
        {"type": "radiator", "position": {"x_mm": 200, "y_mm": 1750}},
        {"type": "socket", "position": {"x_mm": 3900, "y_mm": 300}, "note": "double"}
      ]
    },
    {
      "name": "Shower",
      "usage": "Bath",
      "outline": [{"x_mm": 4000, "y_mm": 0}, {"x_mm": 6000, "y_mm": 0}, {"x_mm": 4000, "y_mm": 3000}],
      "wall_ids": [],
      "finishes": [],
      "fixtures": [],
      "ceiling_height_mm": 2400
    }
  ]
})";

}  // namespace

TEST_CASE("room tools: registration and nested schema") {
  Fixture f;

  CHECK(f.port.names() == std::vector<std::string>{"add_rooms", "get_room_schedule"});

  const auto tools = f.port.list_tools();
  const auto& add_rooms = tools[0];
  CHECK(add_rooms.info.annotations.readOnlyHint == false);

  // Nested types appear as definitions, with descriptions, enums and validators.
  const auto& schema = add_rooms.inputSchemaJson;
  CHECK_THAT(schema, ContainsSubstring(R"("description":"Rooms to create; all are created or none")"));
  CHECK_THAT(schema, ContainsSubstring(R"("enum":["Floor","Wall","Ceiling"])"));
  CHECK_THAT(schema, ContainsSubstring(R"("exclusiveMinimum":0)"));
  CHECK_THAT(schema, ContainsSubstring(R"("required":["storey","rooms"])"));  // defaults is optional

  // An enum with value descriptions becomes a list of described constants.
  CHECK_THAT(schema, ContainsSubstring(R"({"description":"Bathroom, shower room or WC","const":"Bath"})"));
  // Sizes of lists and strings, a range, a pattern.
  CHECK_THAT(schema, ContainsSubstring(R"("items":{"$ref":"#/$defs/app__RoomSpec"},"minItems":1)"));
  CHECK_THAT(schema, ContainsSubstring(R"("items":{"$ref":"#/$defs/app__Point"},"minItems":3)"));
  CHECK_THAT(schema, ContainsSubstring(R"("description":"Room name shown in plans, e.g. Kitchen","minLength":1)"));
  CHECK_THAT(schema, ContainsSubstring(R"("allOf":[{"minimum":1800.0,"type":"number"},{"maximum":6000.0,"type":"number"}])"));
  CHECK_THAT(schema, ContainsSubstring(R"("items":{"type":"string","pattern":"^W-[0-9]{3}$"})"));

  // A default: in the schema, and not required.
  const auto& schedule_schema = tools[1].inputSchemaJson;
  CHECK_THAT(schedule_schema, ContainsSubstring(R"("description":"Include the fixtures of each room")"));
  CHECK_THAT(schedule_schema, ContainsSubstring(R"("default":true)"));
  CHECK_THAT(schedule_schema, !ContainsSubstring(R"("required":["walls")"));

  REQUIRE(tools[1].outputSchemaJson.has_value());
  CHECK_THAT(*tools[1].outputSchemaJson, ContainsSubstring(R"("by_usage")"));
}

TEST_CASE("add_rooms creates several rooms with defaults, counts and warnings") {
  Fixture f;

  auto r = f.port.invoke("add_rooms", kAddTwoRooms);
  REQUIRE(r.status == InvokeStatus::Ok);

  // Bedroom: 4 x 3.5 m; one default finish + one of its own; two fixtures.
  CHECK_THAT(r.json, ContainsSubstring(
                         R"({"id":"R-004","name":"Bedroom","area_m2":14.0,"perimeter_m":15.0,"finish_count":2,"fixture_count":2})"));
  // Shower: right triangle 2 x 3 m; only the default finish.
  CHECK_THAT(r.json, ContainsSubstring(R"("id":"R-005","name":"Shower","area_m2":3.0)"));
  CHECK_THAT(r.json, ContainsSubstring(R"({"room":"Shower","message":"No bounding walls given"})"));
  CHECK_THAT(r.json, ContainsSubstring(R"({"room":"Shower","message":"A bath should have a floor finish"})"));
  CHECK_THAT(r.json, ContainsSubstring(R"("totals":{"room_count":2,"area_m2":17.0})"));

  const auto rooms = f.app.model()->rooms();
  REQUIRE(rooms.size() == 5);
  CHECK(rooms[3].ceiling_height_mm == 2600);  // from the defaults
  CHECK(rooms[4].ceiling_height_mm == 2400);  // its own value wins
  CHECK(rooms[3].finishes.size() == 2);
  CHECK(rooms[3].fixtures[1].note == "double");
}

TEST_CASE("add_rooms is all or nothing") {
  Fixture f;

  SECTION("unknown wall") {
    auto r = f.port.invoke("add_rooms", R"({"storey":"EG","rooms":[
      {"name":"Hall","usage":"Corridor","outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0},{"x_mm":1000,"y_mm":1000}],"wall_ids":["W-001"],"finishes":[],"fixtures":[]},
      {"name":"Store","usage":"Storage","outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0},{"x_mm":1000,"y_mm":1000}],"wall_ids":["W-999"],"finishes":[],"fixtures":[]}]})");
    CHECK(r.status == InvokeStatus::ToolFailed);
    CHECK(r.error.code == "unknown_wall");
    CHECK(r.error.message == "Room 'Store' refers to unknown wall 'W-999'");
  }
  SECTION("outline without area: only the tool can tell") {
    auto r = f.port.invoke("add_rooms", R"({"storey":"EG","rooms":[
      {"name":"Line","usage":"Storage","outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0},{"x_mm":2000,"y_mm":0}],"wall_ids":[],"finishes":[],"fixtures":[]}]})");
    CHECK(r.status == InvokeStatus::ToolFailed);
    CHECK(r.error.code == "invalid_outline");
  }
  // The rest is caught by validators while the arguments are parsed; the tool does not run.
  SECTION("outline with two points") {
    auto r = f.port.invoke("add_rooms", R"({"storey":"EG","rooms":[
      {"name":"Line","usage":"Storage","outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0}],"wall_ids":[],"finishes":[],"fixtures":[]}]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK_THAT(r.error.message, ContainsSubstring("outline"));
  }
  SECTION("no rooms") {
    auto r = f.port.invoke("add_rooms", R"({"storey":"EG","rooms":[]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
  }
  SECTION("empty name, wall id of the wrong form, ceiling out of range") {
    const std::string room = R"({"storey":"EG","rooms":[{"name":"NAME","usage":"Storage",
      "outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0},{"x_mm":1000,"y_mm":1000}],
      "wall_ids":[WALLS],"finishes":[],"fixtures":[]CEILING}]})";
    const auto with = [&](std::string name, std::string walls, std::string ceiling) {
      std::string json = room;
      json.replace(json.find("NAME"), 4, name);
      json.replace(json.find("WALLS"), 5, walls);
      json.replace(json.find("CEILING"), 7, ceiling);
      return f.port.invoke("add_rooms", json);
    };
    CHECK(with("Store", "", "").status == InvokeStatus::Ok);
    f.app.open_model(app::BuildingModel::sample());  // undo the room just added
    CHECK(with("", "", "").status == InvokeStatus::InvalidArguments);
    CHECK(with("Store", R"("wall 1")", "").status == InvokeStatus::InvalidArguments);
    CHECK(with("Store", "", R"(,"ceiling_height_mm":900)").status == InvokeStatus::InvalidArguments);
  }
  SECTION("validator deep inside the nesting") {
    auto r = f.port.invoke("add_rooms", R"({"storey":"EG","rooms":[
      {"name":"Hall","usage":"Corridor","outline":[{"x_mm":0,"y_mm":0},{"x_mm":1000,"y_mm":0},{"x_mm":1000,"y_mm":1000}],"wall_ids":[],
       "finishes":[{"surface":"Floor","material":"Screed","thickness_mm":0}],"fixtures":[]}]})");
    CHECK(r.status == InvokeStatus::InvalidArguments);
    CHECK_THAT(r.error.message, ContainsSubstring("thickness_mm"));
  }

  CHECK(f.app.model()->rooms().size() == 3);  // nothing was added in any case
}

TEST_CASE("get_room_schedule groups by storey and totals per usage") {
  Fixture f;

  auto r = f.port.invoke("get_room_schedule", R"({"storeys":[],"usages":[]})");
  REQUIRE(r.status == InvokeStatus::Ok);

  // EG: Living room 5 x 4 m and Kitchen 3 x 4 m; OG1: Bath 2 x 2.5 m.
  CHECK_THAT(r.json, ContainsSubstring(R"("storey":"EG")"));
  CHECK_THAT(r.json, ContainsSubstring(R"("id":"R-001","name":"Living room","usage":"Living","area_m2":20.0,"perimeter_m":18.0)"));
  CHECK_THAT(r.json, ContainsSubstring(R"("walls":[{"id":"W-001","material":"Brick","length_mm":5000.0},{"id":"W-002","material":"Concrete","length_mm":8000.0}])"));
  CHECK_THAT(r.json, ContainsSubstring(R"({"type":"sink","position":{"x_mm":7700.0,"y_mm":1000.0},"note":"double bowl"})"));
  CHECK_THAT(r.json, ContainsSubstring(
                         R"("by_usage":[{"usage":"Living","room_count":1,"area_m2":20.0},{"usage":"Kitchen","room_count":1,"area_m2":12.0}],"totals":{"room_count":2,"area_m2":32.0})"));
  CHECK_THAT(r.json, ContainsSubstring(R"("ceiling_height_mm":2400.0)"));
  CHECK_THAT(r.json, ContainsSubstring(R"(],"totals":{"room_count":3,"area_m2":37.0}})"));
}

TEST_CASE("get_room_schedule filters and leaves out detail on request") {
  Fixture f;

  auto kitchens = f.port.invoke("get_room_schedule", R"({"storeys":["EG"],"usages":["Kitchen","Bath"]})");
  CHECK_THAT(kitchens.json, ContainsSubstring("Kitchen"));
  CHECK_THAT(kitchens.json, !ContainsSubstring("Living room"));
  CHECK_THAT(kitchens.json, !ContainsSubstring(R"("storey":"OG1")"));

  auto large = f.port.invoke("get_room_schedule", R"({"storeys":[],"usages":[],"area":{"min_m2":10,"max_m2":15}})");
  CHECK_THAT(large.json, ContainsSubstring(R"("totals":{"room_count":1,"area_m2":12.0}})"));

  auto brief = f.port.invoke(
      "get_room_schedule", R"({"storeys":["OG1"],"usages":[],"detail":{"walls":false,"fixtures":false}})");
  CHECK_THAT(brief.json, ContainsSubstring(R"("walls":[])"));
  CHECK_THAT(brief.json, ContainsSubstring(R"("fixtures":[])"));
  CHECK_THAT(brief.json, ContainsSubstring("Porcelain tiles"));  // finishes default to included
}

TEST_CASE("room tools work on the model that is open at the time of the call") {
  Fixture f;

  f.app.open_model(std::make_shared<app::BuildingModel>());
  CHECK(f.port.invoke("get_room_schedule", R"({"storeys":[],"usages":[]})").json ==
        R"({"storeys":[],"totals":{"room_count":0,"area_m2":0.0}})");

  f.app.close_model();
  auto closed = f.port.invoke("get_room_schedule", R"({"storeys":[],"usages":[]})");
  CHECK(closed.status == InvokeStatus::ToolFailed);
  CHECK(closed.error.code == "no_model");
}

TEST_CASE("the tool functions of the class can be called directly") {
  app::App app;
  app.open_model(app::BuildingModel::sample());
  const app::RoomTools tools(app);

  const auto schedule = tools.get_room_schedule({.storeys = std::vector<std::string>{"OG1"},
                                                 .usages = std::vector<app::RoomUsage>{},
                                                 .area = std::nullopt,
                                                 .detail = std::nullopt});
  REQUIRE(schedule.storeys.size() == 1);
  CHECK(schedule.storeys[0].rooms[0].name == "Bath");
  CHECK(schedule.totals.area_m2 == 5.0);
}
