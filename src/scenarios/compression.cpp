#include "pd/compression.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace pd {

std::array<Sample, 4> compression_samples() {
    Parameters base;
    base.strain = {0, 0.85, 1.15};
    auto volume = base, strain = base;
    volume.volume.stiffness = 300;
    strain.strain.stiffness = 180;
    auto combined = volume;
    combined.strain = strain.strain;
    return {{{"base", base}, {"volume", volume}, {"strain", strain}, {"combined", combined}}};
}

CompressionRig::CompressionRig(int cells) {
    if (cells < 2 || cells % 2 != 0) throw std::invalid_argument("Need a mid-plane of vertices");
    mesh_ = std::make_shared<const TetMesh>(
        TetMesh::box({cells,cells,cells}, {1,1,1}, {-0.5,0,-0.5}));
    const auto& X = mesh_->vertices();
    for (int i = 0; i < X.rows(); ++i) {
        if (X(i,1) == 0) bottom_.push_back(i);
        if (X(i,1) != 0.5) continue;
        if (X(i,0) == -0.5) sides_[0].push_back(i);
        if (X(i,0) ==  0.5) sides_[1].push_back(i);
        if (X(i,2) == -0.5) sides_[2].push_back(i);
        if (X(i,2) ==  0.5) sides_[3].push_back(i);
    }
    both_ = bottom_;
    for (int i = 0; i < X.rows(); ++i) {
        if (X(i,1) == 1) both_.push_back(i);
    }
}

const std::vector<int>& CompressionRig::fixed(int step) const {
    return step <= held_until ? both_ : bottom_;
}

double CompressionRig::platen_height(int step) const {
    if (step < 0 || step > held_until) throw std::out_of_range("Platen outside driven motion");
    const double angle = std::numbers::pi * std::min(step, load_steps) / load_steps;
    return 1.0 - 0.5 * depth * (1.0 - std::cos(angle));
}

StepReport CompressionRig::advance(Solver& solver, int iterations, double tolerance) const {
    if (&solver.mesh() != mesh_.get()) throw std::invalid_argument("Rig and solver meshes differ");
    if (solver.state().step >= total_steps) throw std::out_of_range("Compression trial finished");
    const int step = static_cast<int>(solver.state().step) + 1;
    const auto& ids = fixed(step);
    if (solver.fixed_vertices() != ids) solver.prepare(solver.parameters(), ids);
    StepInput input;
    input.iterations = iterations;
    input.tolerance = tolerance;
    input.fixed_positions.resize(ids.size(), 3);
    const double height = step <= held_until ? platen_height(step) : 0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        input.fixed_positions.row(i) = mesh_->vertices().row(ids[i]);
        if (i >= bottom_.size()) input.fixed_positions(i,1) = height;
    }
    return solver.step(input);
}

CompressionMetrics CompressionRig::measure(const Solver& solver, const StepReport& report) const {
    const auto& q = solver.state().positions;
    const auto& p = solver.parameters();
    if (&solver.mesh() != mesh_.get() ||
        report.volume_ratios.size() != static_cast<Eigen::Index>(mesh_->elements().size())) {
        throw std::invalid_argument("Mismatched compression measurements");
    }
    double height = 0;
    for (std::size_t i = bottom_.size(); i < both_.size(); ++i) height += q(both_[i],1);
    height /= both_.size() - bottom_.size();
    const auto mean = [&](int side, int axis) {
        double sum = 0;
        for (int id : sides_[side]) sum += q(id,axis);
        return sum / sides_[side].size();
    };
    const double width = 0.5 * (mean(1,0) - mean(0,0) + mean(3,2) - mean(2,2));

    double min_stretch = std::numeric_limits<double>::infinity();
    double max_stretch = 0, sum = 0, top_force = 0, shear = 0, torque = 0;
    int e = 0;
    // Measure the committed state independently of the last local projections.
    for (const auto& element : mesh_->elements()) {
        const auto F = element.rest.deformation_gradient(element.gather(q));
        const auto projected = project_material(F, p);
        if (projected.volume_fallback) throw std::runtime_error("Volume fallback in force measurement");
        min_stretch = std::min(min_stretch, projected.stretches.minCoeff());
        max_stretch = std::max(max_stretch, projected.stretches.maxCoeff());
        // Negative position gradient of the elastic energy only. Inertia and
        // prescribed clamp accelerations do not contribute to this measurement.
        const Eigen::Matrix3d stress = p.total_stiffness() * F - projected.weighted_sum(p);
        for (int i = 0; i < 4; ++i) {
            if (mesh_->vertices()(element.vertices[i],1) == 1) {
                const int id = element.vertices[i];
                const Eigen::Vector3d f = -element.rest.volume * (stress * element.rest.gradient.col(i));
                top_force += f.y();
                shear += f.x();
                torque += q(id,2)*f.x() - q(id,0)*f.z();
            }
        }
        const double error = report.volume_ratios(e++) - 1;
        sum += element.rest.volume * error * error;
    }
    return {height, width, min_stretch, max_stretch, std::sqrt(sum / mesh_->volume()), top_force, shear, torque};
}

}  // namespace pd
