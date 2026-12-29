#pragma once

#include "pd/material.hpp"
#include "pd/mesh.hpp"
#include "pd/contact.hpp"

#include <cstdint>
#include <memory>
#include <optional>

namespace pd {

struct State {
    Positions positions;
    Positions velocities;
    std::uint64_t step = 0;
};

struct SurfaceDrag {
    int face;                  // Boundary triangle ID, fixed throughout the grab.
    Eigen::Vector3d weights;   // Barycentric coordinates in the stored winding.
    Eigen::Vector3d target;
    double stiffness = 65.0;
};

struct StepInput {
    Eigen::Vector3d gravity = Eigen::Vector3d::Zero();
    Positions forces;           // N rows in vertex order. Empty means zero.
    Positions fixed_positions;  // Rows follow fixed_vertices(). Empty holds the last positions.
    int iterations = 5;
    double tolerance = 0.0;     // Positive enables early exit on normalized free-vertex change.
    std::optional<SurfaceDrag> drag;
    std::optional<Collider> collider;
    bool guard_orientation = false;   // Optional post-solve projection for near-collapsed elements.
};

struct Iteration {
    double after_local;        // E(Q^k, P^{k+1})
    double after_global;       // E(Q^{k+1}, P^{k+1})
    double relative_residual;  // Linear solve, normalized by max(1, ||rhs||).
    double relative_change;    // RMS vertex change / rest bounding-box diagonal.
};

struct StepReport {
    std::vector<Iteration> iterations;
    ContactReport contact;
    bool converged = false;
    Eigen::VectorXd volume_ratios;  // Signed det(F) per tetrahedron.
    double volume_ratio = 0.0;
    double min_j = 0.0;
    double raw_min_j = 0.0;           // Before the optional orientation correction.
    int corrections = 0;              // Number of local volume corrections (including repeat visits).
    int nonpositive = 0;
    std::size_t volume_iterations = 0;  // Total inner steps across all local solves.
    std::size_t volume_fallbacks = 0;
    std::size_t volume_reuses = 0;
    double local_ms = 0.0;    // Material projections and RHS assembly.
    double global_ms = 0.0;   // Three-column solve.
    double total_ms = 0.0;    // Entire step including diagnostics.
};

class Solver {
public:
    explicit Solver(std::shared_ptr<const TetMesh> mesh, Parameters parameters = {},
                    std::vector<int> fixed = {});
    ~Solver();

    // Retains the physical state. An identical configuration reuses the factorization.
    void prepare(Parameters parameters, std::vector<int> fixed);
    void reset(State state);
    [[nodiscard]] StepReport step(const StepInput& input = {});

    [[nodiscard]] const TetMesh& mesh() const { return *mesh_; }
    [[nodiscard]] const State& state() const { return state_; }
    [[nodiscard]] const Parameters& parameters() const;
    [[nodiscard]] const Eigen::VectorXd& masses() const;
    [[nodiscard]] const std::vector<int>& fixed_vertices() const;
    [[nodiscard]] std::size_t factorizations() const { return factorizations_; }
    [[nodiscard]] double last_prepare_ms() const { return last_prepare_ms_; }

private:
    struct System;
    std::shared_ptr<const TetMesh> mesh_;
    std::unique_ptr<System> system_;
    State state_;
    std::size_t factorizations_ = 0;
    double last_prepare_ms_ = 0.0;
};

}  // namespace pd
