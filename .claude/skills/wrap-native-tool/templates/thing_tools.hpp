#pragma once

// TEMPLATE: copy to native/app/include/app/<topic>_tools.hpp and replace Thing / thing.
// See ../PLAYBOOK.md. As it stands it wraps BuildingModel::walls() and delete_wall(),
// which stand in for "existing application code".
//
// Tool set: <topic>. Every property of an argument type has a description; result
// types need none.

#include <toolport/tool_port.hpp>

#include <optional>
#include <string>
#include <vector>

#include "app/app.hpp"
#include "app/building_model.hpp"

namespace app {

// ---- find_things: a read-only query ------------------------------------------------

struct FindThingsArgs {
  rfl::Description<"Storey ids to search; empty array = all storeys", std::vector<std::string>> storeys;
  rfl::Description<"Only things at least this long, in millimetres",
                   std::optional<rfl::Validator<double, rfl::ExclusiveMinimum<0>>>>
      min_length_mm;
  // Optional with a default: DefaultVal outermost, the description inside.
  rfl::DefaultVal<rfl::Description<"Largest number of things to return",
                                   rfl::Validator<int, rfl::Minimum<1>, rfl::Maximum<500>>>>
      limit{100};
};

struct FoundThing {
  std::string id;
  std::string storey;
  double length_mm;
};

struct FindThingsResult {
  std::vector<FoundThing> things;
  bool truncated;  // true if there were more than `limit`
};

// ---- remove_things: a change, all or nothing ---------------------------------------

struct RemoveThingsArgs {
  rfl::Description<"Ids of the things to remove, e.g. W-001; all are removed or none",
                   rfl::Validator<std::vector<rfl::Pattern<R"(^W-[0-9]{3}$)", "ThingId">>,
                                  rfl::Size<rfl::Minimum<1>>>>
      ids;
};

struct RemoveThingsResult {
  std::vector<std::string> removed_ids;
};

// ---- the tool set ------------------------------------------------------------------

/// Register once at startup:  app::ThingTools(app).register_on(port);
/// `app` must outlive `port`; the port keeps its own copy of this object.
class ThingTools {
 public:
  explicit ThingTools(App& app);

  void register_on(toolport::ToolPort& port) const;

  FindThingsResult find_things(const FindThingsArgs& args) const;
  toolport::ToolResult<RemoveThingsResult> remove_things(const RemoveThingsArgs& args) const;

 private:
  App* app_;
};

}  // namespace app
