#pragma once

#include "pd/mesh.hpp"

#include <filesystem>

namespace pd {

// Sample a closed, single-shell OBJ at cell centers. The grid fits the model
// bounds with 2..15 cells along its longest axis. Output is a staircase
// approximation, centered in X/Z with Y spanning [0,1]. Thin features can vanish.
[[nodiscard]] TetMesh voxelize_obj(const std::filesystem::path& path, int resolution = 7);

}  // namespace pd
