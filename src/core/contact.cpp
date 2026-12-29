#include "contact_step.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace pd {
namespace {
constexpr double tolerance = 1e-10;
constexpr int max_sweeps = 240;
constexpr double bounce_threshold = 0.25;
}

void Collider::validate() const {
    if (!origin.allFinite() || !velocity.allFinite() ||
        !std::isfinite(friction) || friction < 0 ||
        !(restitution >= 0 && restitution <= 1) ||
        (shape != Shape::plane && shape != Shape::sphere) ||
        (shape == Shape::plane && (!normal.allFinite() || std::abs(normal.norm()-1) > 1e-10)) ||
        (shape == Shape::sphere && (!std::isfinite(radius) || radius <= 0))) {
        throw std::invalid_argument("Invalid collision geometry or response");
    }
}

double Collider::gap(const Eigen::Vector3d& point, double time) const {
    const Eigen::Vector3d delta = point - (origin + time*velocity);
    return shape == Shape::plane ? normal.dot(delta) : delta.norm() - radius;
}

namespace detail {

ContactStep::ContactStep(const Collider& object, double h, const Positions& old, Positions& q,
                         const std::vector<int>& free, const std::vector<int>& fixed)
    : object_(object), h_(h), free_(free), normals_(free.size(),3), offsets_(free.size()),
      lambda_(free.size()), columns_(free.size()) {
    object.validate();
    const Eigen::Vector3d end = object.origin + h*object.velocity;
    if (!end.allFinite()) throw std::invalid_argument("Non-finite obstacle motion");
    for (int id : fixed) {
        if (object.gap(q.row(id),h) < -tolerance) {
            throw std::invalid_argument("Prescribed position inside the obstacle");
        }
    }
    for (int i=0; i<normals_.rows(); ++i) {
        const int id = free[i];
        Eigen::Vector3d n = object.normal;
        double radius = 0;
        if (object.shape == Collider::Shape::sphere) {
            // Tangent at the old radial direction in the obstacle's frame.
            // Staying in this half-space is sufficient to stay outside the sphere.
            n = old.row(id).transpose() - object.origin;
            if (n.norm() < 1e-14) n = Eigen::Vector3d::UnitY();
            else n.normalize();
            radius = object.radius;
        }
        normals_.row(i) = n.transpose();
        offsets_(i) = end.dot(n) + radius;
        const double gap = n.dot(q.row(id)) - offsets_(i);
        if (gap < 0) q.row(id) -= gap*n.transpose();  // feasible local-step initialization
    }
}

void ContactStep::solve(Positions& x, const std::function<Eigen::VectorXd(int)>& column,
                        ContactReport& report) {
    lambda_.setZero();
    for (int i=0; i<x.rows(); ++i) {
        report.free_penetration = std::max(report.free_penetration, -object_.gap(x.row(i),h_));
    }
    // Projected Gauss-Seidel on the contact multipliers. Applying the full
    // response column moves adjacent vertices consistently with H, even for
    // an oblique normal or an active barycentric drag.
    for (int sweep=0; sweep<max_sweeps; ++sweep) {
        ++report.sweeps;
        for (int i=0; i<x.rows(); ++i) {
            const auto n = normals_.row(i);
            const double gap = n.dot(x.row(i)) - offsets_(i);
            if (lambda_(i)==0 && gap>=-tolerance) continue;
            auto& z = columns_[i];
            if (!z.size()) {
                z = column(i);
                if (!z.allFinite() || !(z(i)>0)) throw std::runtime_error("Invalid contact response");
            }
            const double next = std::max(0.0,lambda_(i)-gap/z(i));
            x.noalias() += ((next-lambda_(i))*z)*n;
            lambda_(i) = next;
        }
        double error = 0;
        for (int i=0; i<x.rows(); ++i) {
            const double gap = normals_.row(i).dot(x.row(i)) - offsets_(i);
            error = std::max(error,lambda_(i)>0 ? std::abs(gap) : -gap);
        }
        if (error <= tolerance) {
            report.gap_error = std::max(report.gap_error,error);
            return;
        }
    }
    throw std::runtime_error("Contact iterations did not converge");
}

void ContactStep::constrain_delta(int i,const Eigen::Vector3d& point,Eigen::Vector3d& delta) const {
    const Eigen::Vector3d n=normals_.row(i);
    const double dn=n.dot(delta);
    // Preserve the active contact plane; do not step through inactive ones.
    if (lambda_(i)>0) delta-=dn*n;
    else {
        const double slack=std::max(0.0,n.dot(point)-offsets_(i));
        if (dn < -slack) delta-= (slack+dn)*n;
    }
}

void ContactStep::subtract_reaction(Positions& imbalance) const {
    for (int i=0; i<imbalance.rows(); ++i) imbalance.row(i) -= lambda_(i)*normals_.row(i);
}

void ContactStep::finish(const Positions& q, const Positions& old, const Positions& prediction,
                         const Eigen::VectorXd& mass, Positions& velocities, ContactReport& report) const {
    for (int id=0; id<q.rows(); ++id) {
        report.penetration = std::max(report.penetration,-object_.gap(q.row(id),h_));
    }
    for (int i=0; i<lambda_.size(); ++i) {
        if (lambda_(i) <= 0) continue;
        const int id = free_[i];
        const Eigen::Vector3d n = normals_.row(i);
        const Eigen::Vector3d incident = (prediction.row(id)-old.row(id)).transpose()/h_ - object_.velocity;
        const double incoming = incident.dot(n);
        const double bounce = incoming < -bounce_threshold ? -object_.restitution*incoming : 0.0;
        Eigen::Vector3d relative = velocities.row(id).transpose() - object_.velocity;
        const double vn = relative.dot(n);
        const double correction = std::max(0.0,bounce-vn);
        const Eigen::Vector3d tangent = relative - vn*n;
        // Bound the tangential impulse by mu times the normal impulse.
        const double budget = object_.friction*(h_*lambda_(i)/mass(id) + correction);
        relative += correction*n;
        if (tangent.norm()>0) relative -= std::min(1.0,budget/tangent.norm())*tangent;
        velocities.row(id) = (relative + object_.velocity).transpose();
        report.normal_force += lambda_(i);
        report.points.push_back({id,n,lambda_(i)});
    }
}

}  // namespace detail
}  // namespace pd
