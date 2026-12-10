#pragma once

// Tool contracts of the application.
//
// These structs ARE what the model sees: field names become JSON keys,
// rfl::Description becomes "description" in the schema, rfl::Validator becomes
// "exclusiveMinimum"/... and is enforced when arguments are parsed. Keep them
// separate from the domain types so the contract stays stable when internals change.
//
// Rule: every property of an argument type has a description (a test enforces it).
// Result types need none; their field names should speak for themselves.
//
// What the argument types below use, and what it becomes in the schema:
//   rfl::Description<"...", T>            "description"
//   rfl::Validator<T, ExclusiveMinimum>   "exclusiveMinimum"; checked when parsing
//   rfl::Pattern<regex, name>             "pattern"; checked when parsing
//   std::optional<T>                      not in "required"
//   enum class                            "enum": [...]
// room_tools.hpp shows more: enum value descriptions, defaults, list sizes, ranges.

#include <toolport/tool_port.hpp>

#include <optional>
#include <string>
#include <vector>

#include "app/app.hpp"
#include "app/building_model.hpp"

namespace app {

using PositiveMm = rfl::Validator<double, rfl::ExclusiveMinimum<0>>;

/// A wall id as the application assigns it. The pattern is in the schema, so the model
/// knows the form, and ids of another form are rejected before the tool runs.
using WallId = rfl::Pattern<R"(^W-[0-9]{3}$)", "WallId">;

struct Opening {
  rfl::Description<"Opening width in millimetres", PositiveMm> width_mm;
  rfl::Description<"Opening height in millimetres", PositiveMm> height_mm;
};

struct Wall {
  std::string id;
  std::string storey;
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
  rfl::Description<"Material of the load-bearing layer", Material> material;
  rfl::Description<"Wall length in millimetres", PositiveMm> length_mm;
  rfl::Description<"Wall height in millimetres", PositiveMm> height_mm;
  rfl::Description<"Openings (doors/windows); may be empty", std::vector<Opening>> openings;
  rfl::Description<"CAD layer to put the wall on; default is the storey's wall layer",
                   std::optional<std::string>>
      layer;
};
struct AddWallResult {
  std::string id;
};

// delete_wall
struct DeleteWallArgs {
  rfl::Description<"Id of the wall, e.g. W-001", WallId> id;
};
struct DeleteWallResult {
  std::string deleted_id;
};

/// Registers all tools of the application on the port. Call once at startup.
///
/// The tools keep a reference to `app`, not to a model: every call works on the model
/// that is open at that moment and fails with code "no_model" if none is.
/// `app` must outlive `port`.
void register_wall_tools(toolport::ToolPort& port, App& app);

}  // namespace app
