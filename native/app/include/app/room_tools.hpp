#pragma once

// Second tool set of the application: rooms.
//
// Unlike the wall tools (free function + lambdas), this one is a class: the tool
// functions are member functions and share what they need through the object. The
// contract types are larger on purpose: several levels of nesting, several lists per
// struct, optional groups, enums inside lists.

#include <toolport/tool_port.hpp>

#include <optional>
#include <string>
#include <vector>

#include "app/app.hpp"
#include "app/building_model.hpp"

namespace app {

using PositiveLength = rfl::Validator<double, rfl::ExclusiveMinimum<0>>;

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
  std::optional<std::string> note;
};

struct AreaTotals {
  int room_count;
  double area_m2;
};

// ---- add_rooms ---------------------------------------------------------------------

struct RoomSpec {
  rfl::Description<"Room name shown in plans, e.g. Kitchen", std::string> name;
  RoomUsage usage;
  rfl::Description<"Corner points of the outline in order; at least 3", std::vector<Point>> outline;
  rfl::Description<"Ids of the walls that bound the room, e.g. W-001; may be empty",
                   std::vector<std::string>>
      wall_ids;
  rfl::Description<"Finishes of this room, in addition to the defaults", std::vector<Finish>> finishes;
  rfl::Description<"Fixtures placed in the room; may be empty", std::vector<Fixture>> fixtures;
  rfl::Description<"Clear ceiling height in millimetres; overrides the default",
                   std::optional<PositiveLength>>
      ceiling_height_mm;
};

struct RoomDefaults {
  rfl::Description<"Ceiling height for rooms that give none, in millimetres",
                   std::optional<PositiveLength>>
      ceiling_height_mm;
  rfl::Description<"Finishes applied to every room of this call", std::vector<Finish>> finishes;
};

struct AddRoomsArgs {
  rfl::Description<"Storey the rooms belong to, e.g. EG", std::string> storey;
  rfl::Description<"Rooms to create; all are created or none", std::vector<RoomSpec>> rooms;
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
  rfl::Description<"Name of the room the warning is about", std::string> room;
  std::string message;
};

struct AddRoomsResult {
  std::vector<CreatedRoom> created;
  rfl::Description<"Things worth checking; the rooms were created anyway", std::vector<RoomWarning>>
      warnings;
  AreaTotals totals;
};

// ---- get_room_schedule -------------------------------------------------------------

struct AreaRange {
  rfl::Description<"Smallest floor area in square metres", std::optional<double>> min_m2;
  rfl::Description<"Largest floor area in square metres", std::optional<double>> max_m2;
};

struct ScheduleDetail {
  rfl::Description<"Include the bounding walls of each room; default true", std::optional<bool>> walls;
  rfl::Description<"Include the finishes of each room; default true", std::optional<bool>> finishes;
  rfl::Description<"Include the fixtures of each room; default true", std::optional<bool>> fixtures;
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
  rfl::Description<"Totals per usage on this storey", std::vector<UsageTotal>> by_usage;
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
