#pragma once

// Second tool set of the application: rooms.
//
// Unlike the wall tools (free function + lambdas), this one is a class: the tool
// functions are member functions and share what they need through the object. The
// contract types are larger on purpose: several levels of nesting, several lists per
// struct, optional groups, enums inside lists.
//
// Every property of an argument type has a description (a test enforces it); result
// types need none. Beyond what wall_tools.hpp uses, the argument types here show:
//   rfl::config::enum_descriptions<E>          a description per enum value:
//                                              "oneOf": [{"const", "description"}, ...]
//   rfl::DefaultVal<T> field = value           optional, with "default" in the schema;
//                                              the tool function always gets a value
//   rfl::Validator<vector, rfl::Size<...>>     "minItems" / "maxItems"
//   rfl::Validator<string, rfl::Size<...>>     "minLength" / "maxLength"
//   rfl::Validator<T, Minimum, Maximum>        a range: "minimum" and "maximum"
// All validators are checked when the arguments are parsed, so the tool function never
// sees a value that violates them.

#include <toolport/tool_port.hpp>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "app/app.hpp"
#include "app/building_model.hpp"
#include "app/wall_tools.hpp"  // WallId

/// Descriptions of the enum values. Worth it where the names alone leave room for
/// doubt; the model then sees what each value means instead of guessing. Must be
/// visible wherever a schema with this enum is generated, so keep it next to the
/// contract types.
template <>
struct rfl::config::enum_descriptions<app::RoomUsage> {
  static constexpr bool has_descriptions = true;
  static constexpr std::string_view get(app::RoomUsage value) {
    switch (value) {
      case app::RoomUsage::Living:
        return "Living room, bedroom, study: any room people stay in";
      case app::RoomUsage::Kitchen:
        return "Room for cooking, also an open kitchen area";
      case app::RoomUsage::Bath:
        return "Bathroom, shower room or WC";
      case app::RoomUsage::Corridor:
        return "Hall, corridor, staircase landing";
      case app::RoomUsage::Storage:
        return "Storage and utility rooms nobody stays in";
    }
    return "";
  }
};

namespace app {

using PositiveLength = rfl::Validator<double, rfl::ExclusiveMinimum<0>>;
using NonEmptyText = rfl::Validator<std::string, rfl::Size<rfl::Minimum<1>>>;
using CeilingHeightMm = rfl::Validator<double, rfl::Minimum<1800>, rfl::Maximum<6000>>;

// ---- shared building blocks --------------------------------------------------------

struct Point {
  rfl::Description<"X coordinate in millimetres", double> x_mm;
  rfl::Description<"Y coordinate in millimetres", double> y_mm;
};

struct Finish {
  rfl::Description<"Surface the finish is applied to", Surface> surface;
  rfl::Description<"Material name, e.g. Oak parquet", std::string> material;
  rfl::Description<"Layer thickness in millimetres", PositiveLength> thickness_mm;
};

struct Fixture {
  rfl::Description<"Kind of fixture, e.g. sink, radiator, socket", std::string> type;
  rfl::Description<"Position inside the room", Point> position;
  rfl::Description<"Free text for the planner, e.g. double bowl", std::optional<std::string>> note;
};

struct AreaTotals {
  int room_count;
  double area_m2;
};

// ---- add_rooms ---------------------------------------------------------------------

struct RoomSpec {
  rfl::Description<"Room name shown in plans, e.g. Kitchen", NonEmptyText> name;
  rfl::Description<"What the room is used for", RoomUsage> usage;
  rfl::Description<"Corner points of the outline in order",
                   rfl::Validator<std::vector<Point>, rfl::Size<rfl::Minimum<3>>>>
      outline;
  rfl::Description<"Ids of the walls that bound the room, e.g. W-001; may be empty",
                   std::vector<WallId>>
      wall_ids;
  rfl::Description<"Finishes of this room, in addition to the defaults", std::vector<Finish>> finishes;
  rfl::Description<"Fixtures placed in the room; may be empty", std::vector<Fixture>> fixtures;
  rfl::Description<"Clear ceiling height in millimetres; overrides the default",
                   std::optional<CeilingHeightMm>>
      ceiling_height_mm;
};

struct RoomDefaults {
  rfl::Description<"Ceiling height for rooms that give none, in millimetres",
                   std::optional<CeilingHeightMm>>
      ceiling_height_mm;
  rfl::Description<"Finishes applied to every room of this call", std::vector<Finish>> finishes;
};

struct AddRoomsArgs {
  rfl::Description<"Storey the rooms belong to, e.g. EG", std::string> storey;
  rfl::Description<"Rooms to create; all are created or none",
                   rfl::Validator<std::vector<RoomSpec>, rfl::Size<rfl::Minimum<1>>>>
      rooms;
  rfl::Description<"Values shared by all rooms of this call", std::optional<RoomDefaults>> defaults;
};

struct CreatedRoom {
  std::string id;
  std::string name;
  double area_m2;
  double perimeter_m;
  int finish_count;
  int fixture_count;
};

struct RoomWarning {
  std::string room;
  std::string message;
};

struct AddRoomsResult {
  std::vector<CreatedRoom> created;
  std::vector<RoomWarning> warnings;  // things worth checking; the rooms were created anyway
  AreaTotals totals;
};

// ---- get_room_schedule -------------------------------------------------------------

struct AreaRange {
  rfl::Description<"Smallest floor area in square metres", std::optional<double>> min_m2;
  rfl::Description<"Largest floor area in square metres", std::optional<double>> max_m2;
};

struct ScheduleDetail {
  // Optional with a default: the schema carries "default": true, and the tool function
  // reads a plain bool instead of unwrapping an optional. DefaultVal must be the
  // outermost wrapper, with the description inside.
  rfl::DefaultVal<rfl::Description<"Include the bounding walls of each room", bool>> walls{true};
  rfl::DefaultVal<rfl::Description<"Include the finishes of each room", bool>> finishes{true};
  rfl::DefaultVal<rfl::Description<"Include the fixtures of each room", bool>> fixtures{true};
};

struct GetRoomScheduleArgs {
  rfl::Description<"Storeys to list; empty array = all storeys", std::vector<std::string>> storeys;
  rfl::Description<"Usages to list; empty array = all usages", std::vector<RoomUsage>> usages;
  rfl::Description<"Only rooms whose floor area is in this range", std::optional<AreaRange>> area;
  rfl::Description<"Which parts of a room to include", std::optional<ScheduleDetail>> detail;
};

struct WallRef {
  std::string id;
  Material material;
  double length_mm;
};

struct RoomEntry {
  std::string id;
  std::string name;
  RoomUsage usage;
  double area_m2;
  double perimeter_m;
  std::optional<double> ceiling_height_mm;
  std::vector<Point> outline;
  std::vector<WallRef> walls;
  std::vector<Finish> finishes;
  std::vector<Fixture> fixtures;
};

struct UsageTotal {
  RoomUsage usage;
  int room_count;
  double area_m2;
};

struct StoreySchedule {
  std::string storey;
  std::vector<RoomEntry> rooms;
  std::vector<UsageTotal> by_usage;
  AreaTotals totals;
};

struct GetRoomScheduleResult {
  std::vector<StoreySchedule> storeys;
  AreaTotals totals;
};

// ---- the tool set ------------------------------------------------------------------

/// The room tools. Create one with the application and register it once at startup:
///
///   app::RoomTools(app).register_on(port);
///
/// Like every tool, they work on the model that is open at the time of the call.
/// `app` must outlive `port`; the RoomTools object itself may be a temporary, the port
/// keeps its own copy.
class RoomTools {
 public:
  explicit RoomTools(App& app);

  /// Registers add_rooms and get_room_schedule.
  void register_on(toolport::ToolPort& port) const;

  // The tool functions. Public so they can be called directly, e.g. from tests.
  toolport::ToolResult<AddRoomsResult> add_rooms(const AddRoomsArgs& args) const;
  GetRoomScheduleResult get_room_schedule(const GetRoomScheduleArgs& args) const;

 private:
  App* app_;
};

}  // namespace app
