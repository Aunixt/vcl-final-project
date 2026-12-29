#pragma once

#include "pd/contact.hpp"
#include "pd/mesh.hpp"

#include <functional>

namespace pd::detail {

// Freeze supporting half-spaces for one time step. Their responses use the
// same factor as the material solve and are built only for active vertices.
class ContactStep {
public:
    ContactStep(const Collider& object, double h, const Positions& old, Positions& q,
                const std::vector<int>& free, const std::vector<int>& fixed);

    void solve(Positions& solution, const std::function<Eigen::VectorXd(int)>& column,
               ContactReport& report);
    void constrain_delta(int i,const Eigen::Vector3d& point,Eigen::Vector3d& delta) const;
    void subtract_reaction(Positions& imbalance) const;
    void finish(const Positions& q, const Positions& old, const Positions& prediction,
                const Eigen::VectorXd& mass, Positions& velocities, ContactReport& report) const;

private:
    const Collider& object_;
    double h_;
    const std::vector<int>& free_;
    Positions normals_;
    Eigen::VectorXd offsets_, lambda_;
    std::vector<Eigen::VectorXd> columns_;
};

}  // namespace pd::detail
