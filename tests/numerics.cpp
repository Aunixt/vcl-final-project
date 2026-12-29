#include "pd/tetrahedron.hpp"

#include <Eigen/SVD>
#include <Eigen/SparseCholesky>
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {

using pd::TetPositions;
using pd::RestTet;
using Eigen::Matrix3d;

void require(bool condition, const char* what) {
    if (!condition) throw std::runtime_error(what);
}

// docs/verification.md, case 1. A skew reference element detects inverse/transpose mistakes.
void check_reference_geometry() {
    TetPositions X, Q;
    X << 0,0,0,   2,0,0,   1,1,0,   0,0,1;
    Q << 3,1,-2,  3,3,-2,  2,2,-2,  3,1,-1;
    Matrix3d R;
    R << 0,-1,0,  1,0,0,  0,0,1;

    const auto tet = RestTet::from_positions(X);
    require(std::abs(tet.volume - 1.0 / 3.0) < 1e-12, "rest volume");
    require(tet.deformation_gradient(X).isIdentity(1e-12), "rest pose");
    require(tet.deformation_gradient(Q).isApprox(R, 1e-12), "rigid motion");
    require(RestTet::from_positions(1e-6 * X).deformation_gradient(1e-6 * Q).isApprox(R, 1e-12),
            "unit conversion");

    for (int i = 0; i < 2; ++i) {
        TetPositions invalid = X;
        if (i == 0) invalid.row(3) = invalid.row(2);
        else invalid.row(1).swap(invalid.row(2));
        try {
            (void)RestTet::from_positions(invalid);
        } catch (const std::invalid_argument&) {
            continue;
        }
        throw std::runtime_error("accepted a collapsed or reversed rest element");
    }
}

// Case 2 checks the numerical backend on a known, positive-determinant input.
// The constants and one-step system belong to this fixture, not to a time integrator.
void check_one_global_step() {
    TetPositions X, Y, expected;
    X << 0,0,0,  1,0,0,  0,1,0,  0,0,1;
    Y << 0,0,0,  0,2,0, -1,0,0,  0,0,1;
    expected << 0,0.2,0,  0,1.6,0,  -1,0.1,0,  0,0.1,1;

    const auto tet = RestTet::from_positions(X);
    const auto& G = tet.gradient;
    const Eigen::JacobiSVD<Matrix3d, Eigen::ComputeFullU | Eigen::ComputeFullV>
        svd(tet.deformation_gradient(Y));
    require(svd.info() == Eigen::Success, "3x3 SVD");
    const Matrix3d P = svd.matrixV() * svd.matrixU().transpose();

    // Both m/h^2 and the rotation weight are 4. Divide the equation by 4.
    const Eigen::Matrix4d stiffness = G.transpose() * G;
    std::vector<Eigen::Triplet<double>> entries;
    for (int i = 0; i < 4; ++i) {
        entries.emplace_back(i, i, 1.0);
        for (int j = 0; j < 4; ++j) {
            if (stiffness(i, j) != 0.0) entries.emplace_back(i, j, stiffness(i, j));
        }
    }
    Eigen::SparseMatrix<double> H(4, 4);
    H.setFromTriplets(entries.begin(), entries.end());
    Eigen::SimplicialLLT<Eigen::SparseMatrix<double>> factor(H);
    require(factor.info() == Eigen::Success, "Cholesky factorization");

    const TetPositions B = Y + G.transpose() * P;
    const TetPositions Q = factor.solve(B);
    require(factor.info() == Eigen::Success && Q.isApprox(expected, 1e-12), "three-column solve");
    const double energy = 2 * ((Q - Y).squaredNorm() + (G * Q - P).squaredNorm());
    require(std::abs(energy - 0.8) < 1e-12, "fixed-target objective");
    const TetPositions shift = TetPositions::Ones();
    const TetPositions moved = factor.solve(B + shift);
    require(moved.isApprox(expected + shift, 1e-12), "reuse of factorization");
    std::cout << "PASS  One local/global step, E = " << energy
              << ", residual = " << (H * Q - B).norm() << ", second RHS passed\n";
}

}  // namespace

int main() {
    try {
        check_reference_geometry();
        std::cout << "PASS  Rest tetrahedron, rigid motion, scale and invalid inputs\n";
        check_one_global_step();
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
