#pragma once

#include "pd/tetrahedron.hpp"

#include <array>
#include <vector>

namespace pd {

using Positions = Eigen::Matrix<double, Eigen::Dynamic, 3>;
using Tet = std::array<int, 4>;

struct Element {
    Tet vertices;
    RestTet rest;

    [[nodiscard]] TetPositions gather(const Positions& q) const {
        TetPositions local;
        for (int i = 0; i < 4; ++i) local.row(i) = q.row(vertices[i]);
        return local;
    }
};

struct BoundaryFace {
    std::array<int, 3> vertices;  // Counterclockwise as seen from outside.
    int element;
};

class TetMesh {
public:
    // Input tetrahedra use positive orientation. All vertex IDs are zero-based.
    TetMesh(Positions vertices, const std::vector<Tet>& tetrahedra);

    static TetMesh box(const Eigen::Vector3i& cells, const Eigen::Vector3d& size,
                       const Eigen::Vector3d& origin = Eigen::Vector3d::Zero());

    [[nodiscard]] const Positions& vertices() const { return vertices_; }
    [[nodiscard]] const std::vector<Element>& elements() const { return elements_; }
    [[nodiscard]] const std::vector<BoundaryFace>& boundary() const { return boundary_; }
    [[nodiscard]] const Eigen::VectorXd& vertex_volumes() const { return vertex_volumes_; }
    [[nodiscard]] double volume() const { return volume_; }
    [[nodiscard]] double diameter() const { return diameter_; }

private:
    Positions vertices_;
    std::vector<Element> elements_;
    std::vector<BoundaryFace> boundary_;
    Eigen::VectorXd vertex_volumes_;
    double volume_ = 0.0;
    double diameter_ = 0.0;
};

}  // namespace pd
