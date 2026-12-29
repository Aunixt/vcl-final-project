#pragma once

#include <Eigen/Core>

namespace pd {

// Rows are vertices, columns are Cartesian coordinates. Local vertex 0 is the origin.
using TetPositions = Eigen::Matrix<double, 4, 3>;
using TetGradient = Eigen::Matrix<double, 3, 4>;

// Closest proper rotation in the Frobenius norm, including for reflected inputs.
[[nodiscard]] Eigen::Matrix3d project_rotation(const Eigen::Matrix3d& F);

struct RestTet {
    TetGradient gradient;
    double volume;

    // Mesh generation must establish positive orientation before preprocessing.
    static RestTet from_positions(const TetPositions& rest);
    [[nodiscard]] Eigen::Matrix3d deformation_gradient(const TetPositions& current) const;
};

}  // namespace pd
