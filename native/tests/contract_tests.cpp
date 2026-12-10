// Rules that hold for the contracts of all tools of the application.

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

#include "app/app.hpp"
#include "app/room_tools.hpp"
#include "app/wall_tools.hpp"

namespace {

/// Adds "<where>.<property>" for every property in `schema` that has no description.
void collect_undescribed(const rfl::Generic::Object& schema, const std::string& where,
                         std::vector<std::string>& missing, int& checked) {
  const auto found = schema.get("properties");
  if (!found) return;
  // Named, not a temporary inside the loop header: that would be gone before the first round.
  const rfl::Generic::Object properties = found.value().to_object().value();
  for (const auto& [name, property] : properties) {
    ++checked;
    const auto object = property.to_object();
    if (!object || !object.value().get("description")) {
      missing.push_back(where + "." + name);
    }
  }
}

}  // namespace

// A new tool or a new argument without a description fails here, with its name.
TEST_CASE("every property of every tool's arguments has a description") {
  app::App app;
  toolport::ToolPort port;
  app::register_wall_tools(port, app);
  app::RoomTools(app).register_on(port);

  std::vector<std::string> missing;
  int checked = 0;
  for (const auto& tool : port.list_tools()) {
    const auto schema = rfl::json::read<rfl::Generic>(tool.inputSchemaJson).value().to_object().value();
    collect_undescribed(schema, tool.info.name, missing, checked);  // hand-written schemas of dynamic tools
    if (const auto found = schema.get("$defs")) {  // generated schemas: all nested types
      const rfl::Generic::Object defs = found.value().to_object().value();
      for (const auto& [type_name, definition] : defs) {
        collect_undescribed(definition.to_object().value(), tool.info.name + ": " + type_name, missing,
                            checked);
      }
    }
  }

  CAPTURE(missing);
  CHECK(missing.empty());
  CHECK(checked > 30);  // the walk above really found the properties
}
