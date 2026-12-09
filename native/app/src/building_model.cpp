#include "app/building_model.hpp"

#include <algorithm>
#include <cstdio>

namespace app {

BuildingModel::BuildingModel() {
  add_wall({.storey = "EG",
            .material = Material::Brick,
            .length_mm = 5000,
            .height_mm = 2750,
            .openings = {{.width_mm = 900, .height_mm = 2100}},
            .layer = "Walls_EG"});
  add_wall({.storey = "EG", .material = Material::Concrete, .length_mm = 8000, .height_mm = 2750});
  add_wall({.storey = "OG1",
            .material = Material::Timber,
            .length_mm = 4200,
            .height_mm = 2600,
            .openings = {{.width_mm = 1200, .height_mm = 1400}, {.width_mm = 800, .height_mm = 1400}}});
}

std::vector<WallData> BuildingModel::walls() const {
  std::lock_guard lock(mutex_);
  return walls_;
}

std::string BuildingModel::add_wall(WallData wall) {
  std::lock_guard lock(mutex_);
  char id[16];
  std::snprintf(id, sizeof(id), "W-%03d", next_id_++);
  wall.id = id;
  walls_.push_back(std::move(wall));
  return walls_.back().id;
}

bool BuildingModel::delete_wall(const std::string& id) {
  std::lock_guard lock(mutex_);
  auto it = std::find_if(walls_.begin(), walls_.end(),
                         [&](const WallData& w) { return w.id == id; });
  if (it == walls_.end()) {
    return false;
  }
  walls_.erase(it);
  return true;
}

}  // namespace app
