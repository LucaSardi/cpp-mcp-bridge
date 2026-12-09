#include "app/wall_tools.hpp"

#include <algorithm>
#include <map>

namespace app {

namespace detail {
// Output of count_walls_by_material. Not in the anonymous namespace: reflect-cpp needs
// types with linkage.
struct CountResult {
  std::map<std::string, int> counts;
};
}  // namespace detail

namespace {

Opening to_contract(const OpeningData& o) {
  return Opening{.width_mm = PositiveMm(o.width_mm), .height_mm = PositiveMm(o.height_mm)};
}

OpeningData to_domain(const Opening& o) {
  return OpeningData{.width_mm = o.width_mm.value().value(),
                     .height_mm = o.height_mm.value().value()};
}

Wall to_contract(const WallData& w) {
  Wall wall{.id = w.id,
            .storey = w.storey,
            .material = w.material,
            .length_mm = w.length_mm,
            .height_mm = w.height_mm,
            .openings = {},
            .layer = w.layer};
  for (const auto& o : w.openings) {
    wall.openings.push_back(to_contract(o));
  }
  return wall;
}

void register_editing_tools(toolport::ToolPort& port, BuildingModel& model) {
  port.add<AddWallArgs, AddWallResult>(
      {.name = "add_wall",
       .title = "Add wall",
       .description = "Adds a straight wall to a storey and returns its id.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = false,
                       .idempotentHint = false,  // every call creates another wall
                       .openWorldHint = false}},
      // Form 1: ToolResult<Out> - return the output or toolport::failure(message, code).
      [&model](const AddWallArgs& args) -> toolport::ToolResult<AddWallResult> {
        WallData wall{.storey = args.storey.value(),
                      .material = args.material,
                      .length_mm = args.length_mm.value().value(),
                      .height_mm = args.height_mm.value().value(),
                      .openings = {},
                      .layer = args.layer};
        for (const auto& o : args.openings.value()) {
          if (o.width_mm.value().value() >= wall.length_mm) {
            return toolport::failure("An opening is wider than the wall", "opening_too_wide");
          }
          wall.openings.push_back(to_domain(o));
        }
        return AddWallResult{.id = model.add_wall(std::move(wall))};
      });

  port.add<DeleteWallArgs, DeleteWallResult>(
      {.name = "delete_wall",
       .title = "Delete wall",
       .description = "Deletes a wall by id. This cannot be undone.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = true,
                       .idempotentHint = true,  // deleting twice leaves the same state
                       .openWorldHint = false}},
      // Form 2: success flag, output and error as out-parameters.
      [&model](const DeleteWallArgs& args, DeleteWallResult& out, toolport::ToolFailure& error) {
        if (!model.delete_wall(args.id.value())) {
          error = {.message = "No wall with id '" + args.id.value() + "'", .code = "not_found"};
          return false;
        }
        out.deleted_id = args.id.value();
        return true;
      });
}

// A dynamic tool: schema and handler are plain JSON, no C++ contract types.
// In a real application this could come from a plugin manifest or a script.
constexpr const char* kCountInputSchema = R"({
  "type": "object",
  "properties": {
    "storey": { "type": "string", "description": "Only count walls on this storey" }
  },
  "additionalProperties": false
})";

constexpr const char* kCountOutputSchema = R"({
  "type": "object",
  "properties": {
    "counts": { "type": "object", "additionalProperties": { "type": "integer" } }
  },
  "required": ["counts"]
})";

}  // namespace

void register_wall_tools(toolport::ToolPort& port, BuildingModel& model, bool editing_enabled) {
  port.add<GetWallsArgs, GetWallsResult>(
      {.name = "get_walls",
       .title = "Get walls",
       .description = "Lists walls with their openings, optionally filtered by storey and material.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true, .openWorldHint = false}},
      // Tools that cannot fail simply return the output.
      [&model](const GetWallsArgs& args) {
        const auto& storeys = args.storeys.value();
        const auto& material = args.material.value();
        GetWallsResult result;
        for (const auto& w : model.walls()) {
          const bool storey_ok =
              storeys.empty() || std::find(storeys.begin(), storeys.end(), w.storey) != storeys.end();
          const bool material_ok = !material || *material == w.material;
          if (storey_ok && material_ok) {
            result.walls.push_back(to_contract(w));
          }
        }
        return result;
      });

  port.add<SetEditModeArgs, SetEditModeResult>(
      {.name = "set_edit_mode",
       .title = "Set edit mode",
       .description = "Enables or disables editing. While disabled, add_wall and delete_wall "
                      "are not available.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = false,
                       .idempotentHint = true,
                       .openWorldHint = false},
       .metaJson = R"({"com.example/category":"session"})"},
      [&port, &model](const SetEditModeArgs& args) {
        // Changing the tool set from inside a tool is fine: the port holds no lock here.
        // The batch turns both changes into a single notification.
        {
          auto batch = port.batch_changes();
          if (args.enabled.value()) {
            register_editing_tools(port, model);
          } else {
            port.remove("add_wall");
            port.remove("delete_wall");
          }
        }
        return SetEditModeResult{.editing_enabled = args.enabled.value(),
                                 .available_tools = port.names()};
      });

  port.add_dynamic(
      {.name = "count_walls_by_material",
       .title = "Count walls by material",
       .description = "Counts walls per material, optionally on one storey.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true, .openWorldHint = false}},
      kCountInputSchema, kCountOutputSchema,
      [&model](std::string_view args_json) -> toolport::ToolResult<std::string> {
        auto args = rfl::json::read<rfl::Generic>(args_json).value().to_object().value();
        std::optional<std::string> storey;
        if (auto value = args.get("storey")) {
          auto text = value.value().to_string();
          if (!text) {
            // Form 3: throw - works from any depth of the call stack.
            throw toolport::ToolError("'storey' must be a string", "invalid_storey");
          }
          storey = text.value();
        }
        detail::CountResult result;
        for (const auto& w : model.walls()) {
          if (!storey || w.storey == *storey) {
            result.counts[rfl::enum_to_string(w.material)] += 1;
          }
        }
        return rfl::json::write(result);
      });

  if (editing_enabled) {
    register_editing_tools(port, model);
  }
}

}  // namespace app
