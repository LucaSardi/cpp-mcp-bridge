#include "app/building_model.hpp"

#include <algorithm>
#include <cstdio>

namespace app {

std::shared_ptr<BuildingModel> BuildingModel::sample() {
  auto model = std::make_shared<BuildingModel>();
  model->add_wall({.storey = "EG",
                   .material = Material::Brick,
                   .length_mm = 5000,
                   .height_mm = 2750,
                   .openings = {{.width_mm = 900, .height_mm = 2100}},
                   .layer = "Walls_EG"});
  model->add_wall({.storey = "EG", .material = Material::Concrete, .length_mm = 8000, .height_mm = 2750});
  model->add_wall({.storey = "OG1",
                   .material = Material::Timber,
                   .length_mm = 4200,
                   .height_mm = 2600,
                   .openings = {{.width_mm = 1200, .height_mm = 1400}, {.width_mm = 800, .height_mm = 1400}}});

  model->add_rooms({
      {.name = "Living room",
       .storey = "EG",
       .usage = RoomUsage::Living,
       .outline = {{0, 0}, {5000, 0}, {5000, 4000}, {0, 4000}},
       .wall_ids = {"W-001", "W-002"},
       .finishes = {{.surface = Surface::Floor, .material = "Oak parquet", .thickness_mm = 15}},
       .fixtures = {{.type = "radiator", .position = {200, 2000}}}},
      {.name = "Kitchen",
       .storey = "EG",
       .usage = RoomUsage::Kitchen,
       .outline = {{5000, 0}, {8000, 0}, {8000, 4000}, {5000, 4000}},
       .wall_ids = {"W-002"},
       .finishes = {{.surface = Surface::Floor, .material = "Porcelain tiles", .thickness_mm = 10},
                    {.surface = Surface::Wall, .material = "Ceramic tiles", .thickness_mm = 8}},
       .fixtures = {{.type = "sink", .position = {7700, 1000}, .note = "double bowl"},
                    {.type = "socket", .position = {5200, 3800}}}},
      {.name = "Bath",
       .storey = "OG1",
       .usage = RoomUsage::Bath,
       .outline = {{0, 0}, {2000, 0}, {2000, 2500}, {0, 2500}},
       .wall_ids = {"W-003"},
       .finishes = {{.surface = Surface::Floor, .material = "Porcelain tiles", .thickness_mm = 10}},
       .fixtures = {{.type = "bathtub", .position = {1000, 400}}},
       .ceiling_height_mm = 2400},
  });
  return model;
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

std::vector<RoomData> BuildingModel::rooms() const {
  std::lock_guard lock(mutex_);
  return rooms_;
}

std::vector<std::string> BuildingModel::add_rooms(std::vector<RoomData> rooms) {
  std::lock_guard lock(mutex_);
  std::vector<std::string> ids;
  ids.reserve(rooms.size());
  for (auto& room : rooms) {
    char id[16];
    std::snprintf(id, sizeof(id), "R-%03d", next_room_id_++);
    room.id = id;
    ids.push_back(room.id);
    rooms_.push_back(std::move(room));
  }
  return ids;
}

}  // namespace app
