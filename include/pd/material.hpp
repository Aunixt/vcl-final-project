#pragma once

#include <Eigen/Core>

namespace pd {

// The targets are local. Finite weights allow the solved state to exceed the bounds.
struct Constraint {
    double stiffness;
    double lower;
    double upper;
    bool operator==(const Constraint&) const = default;
};

struct Parameters {
    double time_step = 1.0 / 60.0;
    double density = 1.0;
    double stiffness = 60.0;        // Rotation energy per unit rest volume.
    Constraint strain{0, 0.9, 1.1}; // Principal stretch interval.
    Constraint volume{0, 1, 1};     // Signed volume ratio interval.

    [[nodiscard]] double total_stiffness() const;
    void validate() const;
    bool operator==(const Parameters&) const = default;
};

struct MaterialTargets {
    // Stretches of the input F in descending magnitude, with orientation on the last axis.
    Eigen::Vector3d stretches = Eigen::Vector3d::Ones();
    Eigen::Matrix3d rotation = Eigen::Matrix3d::Identity();
    Eigen::Matrix3d strain = Eigen::Matrix3d::Zero();
    Eigen::Matrix3d volume = Eigen::Matrix3d::Zero();
    int volume_iterations = 0;
    bool volume_fallback = false;  // Inner iteration failed its feasibility or change check.
    bool reused_volume = false;    // A previous feasible target was closer.

    [[nodiscard]] Eigen::Matrix3d weighted_sum(const Parameters& p) const;
    [[nodiscard]] double energy_density(const Eigen::Matrix3d& F, const Parameters& p) const;
};

// Each enabled term sees the same F. Disabled strain/volume targets are left at zero.
[[nodiscard]] MaterialTargets project_material(const Eigen::Matrix3d& F, const Parameters& p,
                                              const Eigen::Matrix3d* previous_volume = nullptr);

}  // namespace pd
