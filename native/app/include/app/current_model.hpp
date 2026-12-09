#pragma once

// How a tool gets at the data it works on.

#include <memory>

#include <toolport/tool_port.hpp>

#include "app/app.hpp"
#include "app/building_model.hpp"

namespace app {

/// The model a tool call works on. Call it at the start of every tool function, so the
/// tool always sees the model that is open now. Hold the returned pointer for the
/// duration of the call: it keeps the model alive if the application replaces it
/// meanwhile. Fails the call with code "no_model" if no model is open.
inline std::shared_ptr<BuildingModel> current_model(const App& app) {
  auto model = app.model();
  if (!model) {
    throw toolport::ToolError("No model is open", "no_model");
  }
  return model;
}

}  // namespace app
