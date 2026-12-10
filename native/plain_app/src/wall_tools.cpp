#include "plain_app/wall_tools.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/building_model.h"
#include "app/current_model.h"

namespace plain_app {

namespace {

using app::Material;
using plainport::Schema;
namespace json = plainport::json;

// ---- enum <-> text: by hand, in one place ------------------------------------------

const char* to_text(Material material) {
  switch (material) {
    case Material::Concrete: return "Concrete";
    case Material::Brick: return "Brick";
    case Material::Timber: return "Timber";
  }
  return "";
}

/// `text` is one of the values the schema allows; the port has checked that.
Material to_material(const std::string& text) {
  for (const Material material : {Material::Concrete, Material::Brick, Material::Timber}) {
    if (text == to_text(material)) return material;
  }
  throw toolport::ToolError("Unknown material '" + text + "'", "invalid_material");
}

Schema material_schema() {
  return Schema::one_of({"Concrete", "Brick", "Timber"});
}

// ---- schemas shared by several tools -----------------------------------------------

Schema opening_schema() {
  return Schema::object()
      .required("width_mm", "Opening width in millimetres", Schema::number().exclusive_min(0))
      .required("height_mm", "Opening height in millimetres", Schema::number().exclusive_min(0));
}

// ---- writing a wall ----------------------------------------------------------------

void write_wall(json::Writer& out, const app::WallData& wall) {
  out.begin_object();
  out.member("id", wall.id);
  out.member("storey", wall.storey);
  out.member("material", to_text(wall.material));
  out.member("length_mm", wall.length_mm);
  out.member("height_mm", wall.height_mm);
  out.key("openings").begin_array();
  for (const auto& opening : wall.openings) {
    out.begin_object();
    out.member("width_mm", opening.width_mm);
    out.member("height_mm", opening.height_mm);
    out.end_object();
  }
  out.end_array();
  if (wall.layer) out.member("layer", *wall.layer);
  out.end_object();
}

}  // namespace

void register_wall_tools(plainport::Port& port, app::App& app) {
  port.add(
      {.name = "get_walls",
       .title = "Get walls",
       .description = "Lists walls with their openings, optionally filtered by storey and material.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true, .openWorldHint = false}},
      Schema::object()
          .required("storeys", "Storey ids to query; empty array = all storeys", Schema::array(Schema::string()))
          .optional("material", "Only return walls of this material", material_schema()),
      [&app](const json::Value& args) -> toolport::ToolResult<std::string> {
        const auto model = app::current_model(app);

        // VALUE -> what the application needs
        std::vector<std::string> storeys;
        for (const json::Value& storey : args["storeys"].items()) {
          storeys.push_back(storey.as_string());
        }
        std::optional<Material> material;
        if (args.has("material")) material = to_material(args["material"].as_string());

        // result -> TEXT
        json::Writer out;
        out.begin_object().key("walls").begin_array();
        for (const auto& wall : model->walls()) {
          const bool storey_ok =
              storeys.empty() || std::find(storeys.begin(), storeys.end(), wall.storey) != storeys.end();
          const bool material_ok = !material || *material == wall.material;
          if (storey_ok && material_ok) write_wall(out, wall);
        }
        out.end_array().end_object();
        return out.str();
      });

  port.add(
      {.name = "add_wall",
       .title = "Add wall",
       .description = "Adds a straight wall to a storey and returns its id.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = false,
                       .idempotentHint = false,  // every call creates another wall
                       .openWorldHint = false}},
      Schema::object()
          .required("storey", "Storey to place the wall on, e.g. EG", Schema::string().min_length(1))
          .required("material", "Material of the load-bearing layer", material_schema())
          .required("length_mm", "Wall length in millimetres", Schema::number().exclusive_min(0))
          .required("height_mm", "Wall height in millimetres", Schema::number().exclusive_min(0))
          .required("openings", "Openings (doors/windows); may be empty", Schema::array(opening_schema()))
          .optional("layer", "CAD layer to put the wall on; default is the storey's wall layer", Schema::string()),
      [&app](const json::Value& args) -> toolport::ToolResult<std::string> {
        const auto model = app::current_model(app);

        app::WallData wall{.storey = args["storey"].as_string(),
                           .material = to_material(args["material"].as_string()),
                           .length_mm = args["length_mm"].as_number(),
                           .height_mm = args["height_mm"].as_number()};
        if (args.has("layer")) wall.layer = args["layer"].as_string();
        for (const json::Value& opening : args["openings"].items()) {
          const double width = opening["width_mm"].as_number();
          if (width >= wall.length_mm) {
            return toolport::failure("An opening is wider than the wall", "opening_too_wide");
          }
          wall.openings.push_back({.width_mm = width, .height_mm = opening["height_mm"].as_number()});
        }

        json::Writer out;
        out.begin_object().member("id", model->add_wall(std::move(wall))).end_object();
        return out.str();
      });

  port.add(
      {.name = "delete_wall",
       .title = "Delete wall",
       .description = "Deletes a wall by id. This cannot be undone.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = true,
                       .idempotentHint = true,  // deleting twice leaves the same state
                       .openWorldHint = false}},
      Schema::object().required("id", "Id of the wall, e.g. W-001", Schema::string().pattern("^W-[0-9]{3}$")),
      [&app](const json::Value& args) -> toolport::ToolResult<std::string> {
        const auto model = app::current_model(app);
        const std::string& id = args["id"].as_string();
        if (!model->delete_wall(id)) {
          return toolport::failure("No wall with id '" + id + "'", "not_found");
        }
        json::Writer out;
        out.begin_object().member("deleted_id", id).end_object();
        return out.str();
      });
}

}  // namespace plain_app
