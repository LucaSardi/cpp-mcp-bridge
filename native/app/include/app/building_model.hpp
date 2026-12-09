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

class BuildingModel {
 public:
  /// An empty model.
  BuildingModel() = default;

  /// A model with three walls on two storeys, for the demo and the tests.
  static std::shared_ptr<BuildingModel> sample();

  std::vector<WallData> walls() const;
  std::string add_wall(WallData wall);  // assigns and returns the id
  bool delete_wall(const std::string& id);

 private:
  mutable std::mutex mutex_;
  std::vector<WallData> walls_;
  int next_id_ = 1;
};

}  // namespace app
