#pragma once

// Tool contracts of the application.
//
// These structs ARE what the model sees: field names become JSON keys,
// rfl::Description becomes "description" in the schema, rfl::Validator becomes
// "exclusiveMinimum"/... and is enforced when arguments are parsed. Keep them
// separate from the domain types so the contract stays stable when internals change.

#include <toolport/tool_port.hpp>

#include <optional>
#include <string>
#include <vector>

#include "app/building_model.hpp"

namespace app {

using PositiveMm = rfl::Validator<double, rfl::ExclusiveMinimum<0>>;

struct Opening {
  rfl::Description<"Opening width in millimetres", PositiveMm> width_mm;
  rfl::Description<"Opening height in millimetres", PositiveMm> height_mm;
};

struct Wall {
  std::string id;
  rfl::Description<"Storey the wall belongs to, e.g. EG or OG1", std::string> storey;
  Material material;
  double length_mm;
  double height_mm;
  std::vector<Opening> openings;
  std::optional<std::string> layer;
};

// get_walls
struct GetWallsArgs {
  rfl::Description<"Storey ids to query; empty array = all storeys", std::vector<std::string>>
      storeys;
  rfl::Description<"Only return walls of this material", std::optional<Material>> material;
};
struct GetWallsResult {
  std::vector<Wall> walls;
};

// add_wall
struct AddWallArgs {
  rfl::Description<"Storey to place the wall on, e.g. EG", std::string> storey;
  Material material;
  rfl::Description<"Wall length in millimetres", PositiveMm> length_mm;
  rfl::Description<"Wall height in millimetres", PositiveMm> height_mm;
  rfl::Description<"Openings (doors/windows); may be empty", std::vector<Opening>> openings;
  std::optional<std::string> layer;
};
struct AddWallResult {
  std::string id;
};

// delete_wall
struct DeleteWallArgs {
  rfl::Description<"Id of the wall, e.g. W-001", std::string> id;
};
struct DeleteWallResult {
  std::string deleted_id;
};

// set_edit_mode
struct SetEditModeArgs {
  rfl::Description<"true registers the editing tools, false removes them", bool> enabled;
};
struct SetEditModeResult {
  bool editing_enabled;
  std::vector<std::string> available_tools;
};

/// Registers all tools of the application on the port.
/// add_wall and delete_wall only exist while edit mode is on, to show that the
/// tool set can change at runtime. `model` must outlive `port`.
void register_wall_tools(toolport::ToolPort& port, BuildingModel& model,
                         bool editing_enabled = false);

}  // namespace app
