#pragma once

// A tiny in-memory "building model" standing in for your real application data.

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace app {

enum class Material { Concrete, Brick, Timber };

struct OpeningData {
  double width_mm = 0;
  double height_mm = 0;
};

struct WallData {
  std::string id;
  std::string storey;
  Material material = Material::Concrete;
  double length_mm = 0;
  double height_mm = 0;
  std::vector<OpeningData> openings;
  std::optional<std::string> layer;
};

enum class RoomUsage { Living, Kitchen, Bath, Corridor, Storage };
enum class Surface { Floor, Wall, Ceiling };

struct PointData {
  double x_mm = 0;
  double y_mm = 0;
};

struct FinishData {
  Surface surface = Surface::Floor;
  std::string material;
  double thickness_mm = 0;
};

struct FixtureData {
  std::string type;
  PointData position;
  std::optional<std::string> note;
};

struct RoomData {
  std::string id;
  std::string name;
  std::string storey;
  RoomUsage usage = RoomUsage::Living;
  std::vector<PointData> outline;      // corner points in order
  std::vector<std::string> wall_ids;   // walls that bound the room
  std::vector<FinishData> finishes;
  std::vector<FixtureData> fixtures;
  std::optional<double> ceiling_height_mm;
};

class BuildingModel {
 public:
  /// An empty model.
  BuildingModel() = default;

  /// A model with three walls and three rooms on two storeys, for the demo and the tests.
  static std::shared_ptr<BuildingModel> sample();

  std::vector<WallData> walls() const;
  std::string add_wall(WallData wall);  // assigns and returns the id
  bool delete_wall(const std::string& id);

  std::vector<RoomData> rooms() const;
  /// Adds all rooms in one step, assigns their ids and returns them in the same order.
  std::vector<std::string> add_rooms(std::vector<RoomData> rooms);

 private:
  mutable std::mutex mutex_;
  std::vector<WallData> walls_;
  std::vector<RoomData> rooms_;
  int next_id_ = 1;
  int next_room_id_ = 1;
};

}  // namespace app
