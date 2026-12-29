#include "pd/material.hpp"
#include "pd/tetrahedron.hpp"

#include <Eigen/LU>
#include <Eigen/SVD>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace pd {
namespace {

using Eigen::Matrix3d;
using Eigen::Vector3d;

struct Frame {
    Matrix3d U, V;
    Vector3d s;

    explicit Frame(const Matrix3d& F) {
        if (!F.allFinite()) throw std::invalid_argument("Non-finite deformation gradient");
        Eigen::JacobiSVD<Matrix3d, Eigen::ComputeFullU | Eigen::ComputeFullV> svd(F);
        if (svd.info() != Eigen::Success) throw std::runtime_error("Material SVD failed");
        U = svd.matrixU();
        V = svd.matrixV();
        s = svd.singularValues();
        // Preserve F while moving any reflection to the smallest stretch.
        if (U.determinant() * V.determinant() < 0.0) {
            U.col(2) *= -1.0;
            s(2) *= -1.0;
        }
    }

    Matrix3d reconstruct(const Vector3d& stretches) const {
        return U * stretches.asDiagonal() * V.transpose();
    }
};

bool valid(const Constraint& c) {
    return std::isfinite(c.stiffness) && c.stiffness >= 0 && c.lower > 0 &&
           c.lower <= c.upper && std::isfinite(c.upper);
}

bool feasible(const Matrix3d& T, const Constraint& interval) {
    const double j = T.determinant();
    constexpr double tol = 1e-10;
    return T.allFinite() && std::isfinite(j) &&
           j >= interval.lower * (1 - tol) && j <= interval.upper * (1 + tol);
}

// Bouaziz et al. (2014), Appendix A, Eq. (26). Normalize lengths so that the
// target product is one. Each new displacement is relative to the original s.
bool solve_product(const Vector3d& s, Vector3d& t, int& iterations) {
    constexpr int limit = 64;
    Vector3d d = Vector3d::Zero();
    t = s;
    while (iterations < limit) {
        const Vector3d g(t[1]*t[2], t[0]*t[2], t[0]*t[1]);
        const double denom = g.squaredNorm();
        if (denom < 1e-24 || !std::isfinite(denom)) return false;
        const double residual = t.prod() - 1.0;
        const Vector3d next = ((g.dot(d) - residual) / denom) * g;
        ++iterations;
        t = s + next;
        if (!t.allFinite()) return false;
        if (std::abs(t.prod() - 1) <= 1e-12 && (next - d).norm() <= 1e-11) {
            return t.minCoeff() > 0.0;
        }
        d = next;
    }
    return false;
}

void project_volume(const Matrix3d& F, const Frame& frame, const Constraint& c,
                    const Matrix3d* previous, MaterialTargets& result) {
    const double j = F.determinant();
    if (j >= c.lower && j <= c.upper) {
        result.volume = F;
        return;
    }

    const double scale = std::cbrt(j < c.lower ? c.lower : c.upper);
    Vector3d t;
    const bool converged = solve_product(frame.s / scale, t, result.volume_iterations);
    if (converged) result.volume = frame.reconstruct(scale * t);
    if (!converged || !feasible(result.volume, c)) {
        result.volume_fallback = true;
        result.volume = scale * result.rotation;
    }
    if (!feasible(result.volume, c)) throw std::runtime_error("Infeasible volume target");

    // The product constraint is nonconvex. Keep a better feasible iterate when
    // the local approximation would increase the previous fixed-position energy.
    const double distance = (F - result.volume).squaredNorm();
    const double roundoff = 1e-14 * std::max(1.0, distance);
    if (previous && feasible(*previous, c) &&
        (F - *previous).squaredNorm() + roundoff < distance) {
        result.volume = *previous;
        result.reused_volume = true;
    }
}

}  // namespace

double Parameters::total_stiffness() const {
    return stiffness + strain.stiffness + volume.stiffness;
}

void Parameters::validate() const {
    const double h2 = time_step * time_step;
    if (!(time_step > 0 && h2 > 0 && density > 0 && stiffness >= 0) ||
        !std::isfinite(h2) || !std::isfinite(density) || !std::isfinite(total_stiffness()) ||
        !valid(strain) || !valid(volume)) {
        throw std::invalid_argument("Invalid time step, density, stiffness or material bounds");
    }
}

Matrix3d project_rotation(const Matrix3d& F) {
    const Frame frame(F);
    return frame.U * frame.V.transpose();
}

MaterialTargets project_material(const Matrix3d& F, const Parameters& p, const Matrix3d* previous) {
    p.validate();
    // 有符号分解 F = U diag(s) V^T。旋转项令主伸长全为 1，应变项逐个截断；
    // 体积项约束三者的乘积，需联合求解。三项独立投影，在全局右端按刚度加权。
    const Frame frame(F);
    MaterialTargets targets;
    targets.stretches = frame.s;
    targets.rotation = frame.U * frame.V.transpose();
    if (p.strain.stiffness > 0) {
        const auto& c = p.strain;
        if (frame.s.minCoeff() >= c.lower && frame.s.maxCoeff() <= c.upper) {
            targets.strain = F;
        } else {
            targets.strain = frame.reconstruct(frame.s.cwiseMax(c.lower).cwiseMin(c.upper));
        }
    }
    if (p.volume.stiffness > 0) project_volume(F, frame, p.volume, previous, targets);
    return targets;
}

Matrix3d MaterialTargets::weighted_sum(const Parameters& p) const {
    Matrix3d sum = p.stiffness * rotation;
    if (p.strain.stiffness > 0) sum += p.strain.stiffness * strain;
    if (p.volume.stiffness > 0) sum += p.volume.stiffness * volume;
    return sum;
}

double MaterialTargets::energy_density(const Matrix3d& F, const Parameters& p) const {
    double value = p.stiffness * (F - rotation).squaredNorm();
    if (p.strain.stiffness > 0) value += p.strain.stiffness * (F - strain).squaredNorm();
    if (p.volume.stiffness > 0) value += p.volume.stiffness * (F - volume).squaredNorm();
    return 0.5 * value;
}

}  // namespace pd
