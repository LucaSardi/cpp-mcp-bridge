#include "app/room_tools.hpp"

#include <cmath>
#include <functional>
#include <map>
#include <set>

#include "app/current_model.hpp"

namespace app {

namespace {

// ---- contract <-> domain -----------------------------------------------------------

PointData to_domain(const Point& p) {
  return PointData{.x_mm = p.x_mm.value(), .y_mm = p.y_mm.value()};
}

Point to_contract(const PointData& p) {
  return Point{.x_mm = p.x_mm, .y_mm = p.y_mm};
}

FinishData to_domain(const Finish& f) {
  return FinishData{.surface = f.surface.value(),
                    .material = f.material.value(),
                    .thickness_mm = f.thickness_mm.value().value()};
}

Finish to_contract(const FinishData& f) {
  return Finish{.surface = f.surface,
                .material = f.material,
                .thickness_mm = PositiveLength(f.thickness_mm)};
}

FixtureData to_domain(const Fixture& f) {
  return FixtureData{.type = f.type.value(), .position = to_domain(f.position.value()), .note = f.note.value()};
}

Fixture to_contract(const FixtureData& f) {
  return Fixture{.type = f.type, .position = to_contract(f.position), .note = f.note};
}

// ---- geometry ----------------------------------------------------------------------

double round2(double value) {
  return std::round(value * 100.0) / 100.0;
}

/// Floor area of a closed outline in square metres (shoelace formula).
double area_m2(const std::vector<PointData>& outline) {
  double twice_area_mm2 = 0;
  for (std::size_t i = 0; i < outline.size(); ++i) {
    const PointData& a = outline[i];
    const PointData& b = outline[(i + 1) % outline.size()];
    twice_area_mm2 += a.x_mm * b.y_mm - b.x_mm * a.y_mm;
  }
  return round2(std::abs(twice_area_mm2) / 2.0 / 1e6);
}

double perimeter_m(const std::vector<PointData>& outline) {
  double length_mm = 0;
  for (std::size_t i = 0; i < outline.size(); ++i) {
    const PointData& a = outline[i];
    const PointData& b = outline[(i + 1) % outline.size()];
    length_mm += std::hypot(b.x_mm - a.x_mm, b.y_mm - a.y_mm);
  }
  return round2(length_mm / 1000.0);
}

bool has_floor_finish(const RoomData& room) {
  for (const auto& finish : room.finishes) {
    if (finish.surface == Surface::Floor) return true;
  }
  return false;
}

template <class T>
bool contains(const std::vector<T>& values, const T& value) {
  for (const auto& v : values) {
    if (v == value) return true;
  }
  return false;
}

}  // namespace

RoomTools::RoomTools(App& app) : app_(&app) {}

void RoomTools::register_on(toolport::ToolPort& port) const {
  // The port stores a copy of this object together with each member function, so the
  // tools stay valid for as long as the port lives.
  port.add<AddRoomsArgs, AddRoomsResult>(
      {.name = "add_rooms",
       .title = "Add rooms",
       .description = "Creates one or more rooms on a storey, with outline, bounding walls, "
                      "finishes and fixtures. Either all rooms are created or none.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = false,
                       .idempotentHint = false,  // every call creates more rooms
                       .openWorldHint = false}},
      std::bind_front(&RoomTools::add_rooms, *this));

  port.add<GetRoomScheduleArgs, GetRoomScheduleResult>(
      {.name = "get_room_schedule",
       .title = "Get room schedule",
       .description = "Lists rooms grouped by storey with areas, bounding walls, finishes and "
                      "fixtures, plus totals per usage, per storey and overall.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true, .openWorldHint = false}},
      std::bind_front(&RoomTools::get_room_schedule, *this));
}

toolport::ToolResult<AddRoomsResult> RoomTools::add_rooms(const AddRoomsArgs& args) const {
  const auto model = current_model(*app_);

  const auto& specs = args.rooms.value().value();  // at least one: the validator saw to it

  std::set<std::string> known_walls;
  for (const auto& wall : model->walls()) {
    known_walls.insert(wall.id);
  }

  std::optional<double> default_height;
  std::vector<FinishData> default_finishes;
  if (const auto& defaults = args.defaults.value()) {
    if (const auto& height = defaults->ceiling_height_mm.value()) {
      default_height = height->value();
    }
    for (const auto& finish : defaults->finishes.value()) {
      default_finishes.push_back(to_domain(finish));
    }
  }

  // Check everything first, so a failure leaves the model untouched.
  std::vector<RoomData> rooms;
  std::vector<RoomWarning> warnings;
  for (const auto& spec : specs) {
    RoomData room{.name = spec.name.value().value(),
                  .storey = args.storey.value(),
                  .usage = spec.usage.value(),
                  .finishes = default_finishes,
                  .ceiling_height_mm = default_height};
    for (const auto& wall_id : spec.wall_ids.value()) {
      room.wall_ids.push_back(wall_id.value());
    }
    for (const auto& point : spec.outline.value().value()) {
      room.outline.push_back(to_domain(point));
    }
    // The schema guarantees three points; that they enclose an area is for the tool to check.
    if (area_m2(room.outline) <= 0) {
      return toolport::failure("The outline of room '" + room.name + "' does not enclose an area",
                               "invalid_outline");
    }
    for (const auto& wall_id : room.wall_ids) {
      if (!known_walls.contains(wall_id)) {
        return toolport::failure("Room '" + room.name + "' refers to unknown wall '" + wall_id + "'",
                                 "unknown_wall");
      }
    }
    for (const auto& finish : spec.finishes.value()) {
      room.finishes.push_back(to_domain(finish));
    }
    for (const auto& fixture : spec.fixtures.value()) {
      room.fixtures.push_back(to_domain(fixture));
    }
    if (const auto& height = spec.ceiling_height_mm.value()) {
      room.ceiling_height_mm = height->value();
    }

    if (room.wall_ids.empty()) {
      warnings.push_back({.room = room.name, .message = "No bounding walls given"});
    }
    if (room.usage == RoomUsage::Bath && !has_floor_finish(room)) {
      warnings.push_back({.room = room.name, .message = "A bath should have a floor finish"});
    }
    rooms.push_back(std::move(room));
  }

  std::vector<CreatedRoom> created;
  AreaTotals totals{.room_count = 0, .area_m2 = 0};
  for (const auto& room : rooms) {
    const double area = area_m2(room.outline);
    created.push_back({.id = {},
                       .name = room.name,
                       .area_m2 = area,
                       .perimeter_m = perimeter_m(room.outline),
                       .finish_count = static_cast<int>(room.finishes.size()),
                       .fixture_count = static_cast<int>(room.fixtures.size())});
    totals.room_count += 1;
    totals.area_m2 = round2(totals.area_m2 + area);
  }

  const std::vector<std::string> ids = model->add_rooms(std::move(rooms));
  for (std::size_t i = 0; i < ids.size(); ++i) {
    created[i].id = ids[i];
  }

  return AddRoomsResult{.created = std::move(created), .warnings = std::move(warnings), .totals = totals};
}

GetRoomScheduleResult RoomTools::get_room_schedule(const GetRoomScheduleArgs& args) const {
  const auto model = current_model(*app_);

  const auto& storeys = args.storeys.value();
  const auto& usages = args.usages.value();

  std::optional<double> min_area;
  std::optional<double> max_area;
  if (const auto& range = args.area.value()) {
    min_area = range->min_m2.value();
    max_area = range->max_m2.value();
  }

  bool with_walls = true;
  bool with_finishes = true;
  bool with_fixtures = true;
  if (const auto& detail = args.detail.value()) {
    with_walls = detail->walls.value().value();
    with_finishes = detail->finishes.value().value();
    with_fixtures = detail->fixtures.value().value();
  }

  std::map<std::string, WallData> walls_by_id;
  for (auto& wall : model->walls()) {
    walls_by_id.emplace(wall.id, std::move(wall));
  }

  // std::map keeps storeys and usages in a stable order.
  struct StoreyRooms {
    std::vector<RoomEntry> rooms;
    std::map<RoomUsage, UsageTotal> by_usage;
    AreaTotals totals{.room_count = 0, .area_m2 = 0};
  };
  std::map<std::string, StoreyRooms> grouped;

  for (const auto& room : model->rooms()) {
    const double area = area_m2(room.outline);
    if (!storeys.empty() && !contains(storeys, room.storey)) continue;
    if (!usages.empty() && !contains(usages, room.usage)) continue;
    if (min_area && area < *min_area) continue;
    if (max_area && area > *max_area) continue;

    RoomEntry entry{.id = room.id,
                    .name = room.name,
                    .usage = room.usage,
                    .area_m2 = area,
                    .perimeter_m = perimeter_m(room.outline),
                    .ceiling_height_mm = room.ceiling_height_mm,
                    .outline = {},
                    .walls = {},
                    .finishes = {},
                    .fixtures = {}};
    for (const auto& point : room.outline) {
      entry.outline.push_back(to_contract(point));
    }
    if (with_walls) {
      for (const auto& wall_id : room.wall_ids) {
        // A wall may have been deleted since the room was created; then it is left out.
        if (auto it = walls_by_id.find(wall_id); it != walls_by_id.end()) {
          entry.walls.push_back(
              {.id = wall_id, .material = it->second.material, .length_mm = it->second.length_mm});
        }
      }
    }
    if (with_finishes) {
      for (const auto& finish : room.finishes) {
        entry.finishes.push_back(to_contract(finish));
      }
    }
    if (with_fixtures) {
      for (const auto& fixture : room.fixtures) {
        entry.fixtures.push_back(to_contract(fixture));
      }
    }

    StoreyRooms& storey = grouped[room.storey];
    UsageTotal& usage = storey.by_usage.try_emplace(room.usage, UsageTotal{room.usage, 0, 0}).first->second;
    usage.room_count += 1;
    usage.area_m2 = round2(usage.area_m2 + area);
    storey.totals.room_count += 1;
    storey.totals.area_m2 = round2(storey.totals.area_m2 + area);
    storey.rooms.push_back(std::move(entry));
  }

  std::vector<StoreySchedule> schedules;
  AreaTotals totals{.room_count = 0, .area_m2 = 0};
  for (auto& [name, storey] : grouped) {
    std::vector<UsageTotal> by_usage;
    for (const auto& [usage, total] : storey.by_usage) {
      by_usage.push_back(total);
    }
    totals.room_count += storey.totals.room_count;
    totals.area_m2 = round2(totals.area_m2 + storey.totals.area_m2);
    schedules.push_back(StoreySchedule{.storey = name,
                                       .rooms = std::move(storey.rooms),
                                       .by_usage = std::move(by_usage),
                                       .totals = storey.totals});
  }
  return GetRoomScheduleResult{.storeys = std::move(schedules), .totals = totals};
}

}  // namespace app
