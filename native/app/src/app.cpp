#include "app/app.hpp"

#include <utility>

namespace app {

std::shared_ptr<BuildingModel> App::model() const {
  std::lock_guard lock(mutex_);
  return model_;
}

void App::open_model(std::shared_ptr<BuildingModel> model) {
  std::lock_guard lock(mutex_);
  model_ = std::move(model);
}

void App::close_model() {
  std::lock_guard lock(mutex_);
  model_.reset();
}

}  // namespace app
