// TEMPLATE: copy to native/app/src/<topic>_tools.cpp. See ../PLAYBOOK.md.

#include "app/thing_tools.hpp"

#include <algorithm>
#include <functional>
#include <set>

#include "app/current_model.hpp"

namespace app {

ThingTools::ThingTools(App& app) : app_(&app) {}

void ThingTools::register_on(toolport::ToolPort& port) const {
  port.add<FindThingsArgs, FindThingsResult>(
      {.name = "find_things",
       .title = "Find things",
       .description = "Lists things by storey and minimum length, with their ids.",
       .annotations = {.readOnlyHint = true, .idempotentHint = true, .openWorldHint = false}},
      std::bind_front(&ThingTools::find_things, *this));

  port.add<RemoveThingsArgs, RemoveThingsResult>(
      {.name = "remove_things",
       .title = "Remove things",
       .description = "Removes things by id. Either all are removed or none. Cannot be undone.",
       .annotations = {.readOnlyHint = false,
                       .destructiveHint = true,
                       .idempotentHint = false,  // a second call fails: the ids are gone
                       .openWorldHint = false}},
      std::bind_front(&ThingTools::remove_things, *this));
}

// A tool that cannot fail returns the result directly.
FindThingsResult ThingTools::find_things(const FindThingsArgs& args) const {
  const auto model = current_model(*app_);  // 1. what is open now; fails with "no_model"

  // 2. unwrap the arguments: Description -> .value(); validated or defaulted -> twice
  const auto& storeys = args.storeys.value();
  std::optional<double> min_length;
  if (const auto& value = args.min_length_mm.value()) {
    min_length = value->value();
  }
  const auto limit = static_cast<std::size_t>(args.limit.value().value().value());

  // 3. call the existing application code, 4. convert to the contract types
  FindThingsResult result{.things = {}, .truncated = false};
  for (const auto& wall : model->walls()) {
    if (!storeys.empty() && std::find(storeys.begin(), storeys.end(), wall.storey) == storeys.end()) continue;
    if (min_length && wall.length_mm < *min_length) continue;
    if (result.things.size() == limit) {
      result.truncated = true;
      break;
    }
    result.things.push_back({.id = wall.id, .storey = wall.storey, .length_mm = wall.length_mm});
  }
  return result;
}

// A tool that can fail returns ToolResult<Out>: the result or toolport::failure(message, code).
toolport::ToolResult<RemoveThingsResult> ThingTools::remove_things(const RemoveThingsArgs& args) const {
  const auto model = current_model(*app_);

  // Check everything before changing anything.
  std::set<std::string> known;
  for (const auto& wall : model->walls()) {
    known.insert(wall.id);
  }
  RemoveThingsResult result;
  for (const auto& id : args.ids.value().value()) {
    if (!known.contains(id.value())) {
      // The message is read by the model: name the value that was wrong.
      return toolport::failure("No thing with id '" + id.value() + "'", "not_found");
    }
    result.removed_ids.push_back(id.value());
  }

  for (const auto& id : result.removed_ids) {
    model->delete_wall(id);  // the existing application code
  }
  return result;
}

}  // namespace app
