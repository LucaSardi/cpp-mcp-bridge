#pragma once

// The running application as the tools see it.
//
// Tools are registered once, but the data they work on changes while the application
// runs: a model is opened, replaced or closed. So a tool never keeps a reference to a
// model. It keeps a reference to the App, which lives as long as the process, and asks
// it for the current model on every call.

#include <memory>
#include <mutex>

#include "app/building_model.hpp"

namespace app {

class App {
 public:
  /// The model that is open right now, or null if none is. The returned pointer keeps
  /// the model alive for as long as the caller holds it, even if the application
  /// replaces or closes the model in the meantime.
  std::shared_ptr<BuildingModel> model() const;

  /// Makes `model` the current model. The previous one is released.
  void open_model(std::shared_ptr<BuildingModel> model);

  void close_model();

 private:
  mutable std::mutex mutex_;
  std::shared_ptr<BuildingModel> model_;
};

}  // namespace app
