#include "pd/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

namespace pd {
namespace {

using Triangle = std::array<int, 3>;
constexpr Triangle outward[] = {{1, 2, 3}, {0, 3, 2}, {0, 1, 3}, {0, 2, 1}};

struct FaceRecord {
    BoundaryFace face;
    bool shared = false;
};

bool same_winding(const Triangle& a, const Triangle& b) {
    for (int i = 0; i < 3; ++i) {
        if (a[0] == b[i]) return a[1] == b[(i + 1) % 3];
    }
    return false;
}

}  // namespace

TetMesh::TetMesh(Positions vertices, const std::vector<Tet>& tetrahedra)
    : vertices_(std::move(vertices)), vertex_volumes_(Eigen::VectorXd::Zero(vertices_.rows())) {
    constexpr auto max_index = std::numeric_limits<int>::max();
    if (vertices_.rows() < 4 || vertices_.rows() > max_index || !vertices_.allFinite() ||
        tetrahedra.empty() || tetrahedra.size() > max_index) {
        throw std::invalid_argument("Invalid mesh size or vertex coordinates");
    }
    diameter_ = (vertices_.colwise().maxCoeff() - vertices_.colwise().minCoeff()).norm();
    if (!(diameter_ > 0.0) || !std::isfinite(diameter_)) {
        throw std::invalid_argument("Invalid mesh extent");
    }

    // Sort only the lookup key. Preserve the oriented face and its owner for rendering.
    std::map<Triangle, FaceRecord> faces;
    elements_.reserve(tetrahedra.size());
    for (const auto& ids : tetrahedra) {
        const int e = static_cast<int>(elements_.size());
        for (int id : ids) {
            if (id < 0 || id >= vertices_.rows()) {
                throw std::invalid_argument("Invalid vertex in tetrahedron " + std::to_string(e));
            }
        }
        Element element{ids, {}};
        try {
            element.rest = RestTet::from_positions(element.gather(vertices_));
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("Tetrahedron " + std::to_string(e) + " - " + error.what());
        }
        elements_.push_back(element);
        volume_ += element.rest.volume;
        for (int id : ids) vertex_volumes_(id) += element.rest.volume / 4.0;

        for (const auto& corners : outward) {
            const Triangle face{ids[corners[0]], ids[corners[1]], ids[corners[2]]};
            Triangle key = face;
            std::sort(key.begin(), key.end());
            auto [it, added] = faces.try_emplace(key, FaceRecord{{face, e}});
            if (!added) {
                auto& previous = it->second;
                if (previous.shared || same_winding(previous.face.vertices, face)) {
                    throw std::invalid_argument("Non-manifold or inconsistent face at tetrahedron " +
                                                std::to_string(e));
                }
                previous.shared = true;
            }
        }
    }
    if (vertex_volumes_.minCoeff() <= 0 || !std::isfinite(volume_)) {
        throw std::invalid_argument("Isolated vertex or invalid lumped volumes");
    }
    for (const auto& [key, record] : faces) {
        if (!record.shared) boundary_.push_back(record.face);
    }
}

TetMesh TetMesh::box(const Eigen::Vector3i& cells, const Eigen::Vector3d& size,
                     const Eigen::Vector3d& origin) {
    if ((cells.array() <= 0).any() || !size.allFinite() || (size.array() <= 0).any() ||
        !origin.allFinite()) {
        throw std::invalid_argument("Expected positive cell counts and extents, and finite origin");
    }
    int vertex_count = 1, tet_count = 6;
    for (int n : cells) {
        constexpr int limit = std::numeric_limits<int>::max();
        if (n >= limit / vertex_count || n > limit / tet_count) {
            throw std::length_error("Box too large for 32-bit mesh indices");
        }
        vertex_count *= n + 1;
        tet_count *= n;
    }

    const int stride[] = {1, cells.x() + 1, (cells.x() + 1) * (cells.y() + 1)};
    const int diagonal = stride[0] + stride[1] + stride[2];
    Positions vertices(vertex_count, 3);
    std::vector<Tet> tets;
    tets.reserve(tet_count);
    // Six monotone paths from the low corner to the high corner. Using the same
    // split in every cell guarantees matching diagonals on their common faces.
    constexpr int axes[][3] = {{0,1,2}, {1,2,0}, {2,0,1}, {0,2,1}, {2,1,0}, {1,0,2}};
    for (int z = 0; z <= cells.z(); ++z) {
        for (int y = 0; y <= cells.y(); ++y) {
            for (int x = 0; x <= cells.x(); ++x) {
                const int v = x + stride[1] * y + stride[2] * z;
                Eigen::Vector3d t = Eigen::Vector3d(x, y, z).cwiseQuotient(cells.cast<double>());
                vertices.row(v) = (origin + size.cwiseProduct(t)).transpose();
                if (x == cells.x() || y == cells.y() || z == cells.z()) continue;
                for (int p = 0; p < 6; ++p) {
                    int a = v + stride[axes[p][0]], b = a + stride[axes[p][1]];
                    if (p >= 3) std::swap(a, b);  // Odd permutations reverse the orientation.
                    tets.push_back({v, a, b, v + diagonal});
                }
            }
        }
    }
    return TetMesh(std::move(vertices), tets);
}

}  // namespace pd
