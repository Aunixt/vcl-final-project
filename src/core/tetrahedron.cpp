#include "pd/tetrahedron.hpp"

#include <Eigen/LU>
#include <Eigen/SVD>
#include <cmath>
#include <stdexcept>

namespace pd {

Eigen::Matrix3d project_rotation(const Eigen::Matrix3d& F) {
    if (!F.allFinite()) throw std::invalid_argument("Non-finite deformation gradient");
    Eigen::JacobiSVD<Eigen::Matrix3d, Eigen::ComputeFullU | Eigen::ComputeFullV> svd(F);
    if (svd.info() != Eigen::Success) throw std::runtime_error("Rotation SVD failed");
    Eigen::Matrix3d U = svd.matrixU();
    const auto& V = svd.matrixV();
    // Eigen orders singular values from large to small. Correct the least costly axis.
    if (U.determinant() * V.determinant() < 0.0) U.col(2) *= -1.0;
    return U * V.transpose();
}

RestTet RestTet::from_positions(const TetPositions& rest) {
    // D takes the three edge differences from a 4-by-3 local position matrix.
    TetGradient D;
    D << -1, 1, 0, 0,
         -1, 0, 1, 0,
         -1, 0, 0, 1;
    const Eigen::Matrix3d Dm = (D * rest).transpose();
    const double determinant = Dm.determinant();
    const double scale = Dm.colwise().norm().maxCoeff();
    // Compare volumes at the element's own length scale, independent of model units.
    constexpr double min_relative_determinant = 1e-12;
    if (!std::isfinite(determinant) || determinant <= min_relative_determinant * scale * scale * scale) {
        throw std::invalid_argument("Expected a finite, positively oriented, nondegenerate tetrahedron");
    }
    RestTet result{Dm.inverse().transpose() * D, determinant / 6.0};
    if (!result.gradient.allFinite() || result.volume <= 0.0) {
        throw std::invalid_argument("Unrepresentable rest gradient or volume");
    }
    return result;
}

Eigen::Matrix3d RestTet::deformation_gradient(const TetPositions& current) const {
    // G * Q stores F transposed. The local SVD operates on F.
    return (gradient * current).transpose();
}

}  // namespace pd
