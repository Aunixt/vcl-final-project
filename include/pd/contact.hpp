#pragma once

#include <Eigen/Core>
#include <vector>

namespace pd {

// One prescribed rigid obstacle, translating at a constant velocity during h.
// origin is a point on the plane or the center of the sphere at the START of h.
struct Collider {
    enum class Shape { plane, sphere };
    Shape shape = Shape::plane;
    Eigen::Vector3d origin = Eigen::Vector3d::Zero();
    Eigen::Vector3d velocity = Eigen::Vector3d::Zero();
    Eigen::Vector3d normal = Eigen::Vector3d::UnitY();
    double radius = 0.4;
    double friction = 0.35;
    double restitution = 0.0;

    void validate() const;
    [[nodiscard]] double gap(const Eigen::Vector3d& point, double time = 0) const;
};

struct ContactPoint {
    int vertex;
    Eigen::Vector3d normal;
    double reaction;  // Normal multiplier of the position solve, excluding velocity correction.
};

struct ContactReport {
    std::vector<ContactPoint> points;
    double normal_force = 0;
    double free_penetration = 0;  // Worst uncorrected global solution in this time step.
    double penetration = 0;       // True maximum depth in the committed state.
    double gap_error = 0;         // Worst complementarity gap in this time step.
    int sweeps = 0;
};

}  // namespace pd
