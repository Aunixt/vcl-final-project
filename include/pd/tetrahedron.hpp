#pragma once

#include <Eigen/Core>

namespace pd {

// Rows are vertices, columns are Cartesian coordinates. Local vertex 0 is the origin.
using TetPositions = Eigen::Matrix<double, 4, 3>;
using TetGradient = Eigen::Matrix<double, 3, 4>;

struct RestTet {
    TetGradient gradient;
    double volume;

    // Mesh generation must establish positive orientation before preprocessing.
    static RestTet from_positions(const TetPositions& rest);
    [[nodiscard]] Eigen::Matrix3d deformation_gradient(const TetPositions& current) const;
};

}  // namespace pd
