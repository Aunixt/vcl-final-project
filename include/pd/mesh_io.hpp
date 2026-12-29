#pragma once

#include "pd/mesh.hpp"

#include <filesystem>

namespace pd {

// Import one face-connected linear tetrahedral solid. Supported text formats are
// Medit .mesh (v1/v2), TetGen .node + .ele and Gmsh .msh (v2.2 ASCII).
// Translate its bounding box to be centered in X/Z with Y in [0,1], preserving
// aspect ratio. Throws std::invalid_argument for unreadable or invalid input.
[[nodiscard]] TetMesh load_tet_mesh(const std::filesystem::path& path);

}  // namespace pd
