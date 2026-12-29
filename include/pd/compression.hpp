#pragma once

#include "pd/solver.hpp"

#include <array>
#include <string_view>

namespace pd {

struct Sample {
    std::string_view name;
    Parameters material;
};

[[nodiscard]] std::array<Sample, 4> compression_samples();

struct CompressionMetrics {
    double height;           // Mean y of the original top face.
    double mid_width;        // Average of x and z spans at the rest mid-plane.
    double min_stretch;
    double max_stretch;
    double volume_rms;       // RMS of J - 1, weighted by rest volume.
    double top_force;        // Upward elastic force on the original top nodes.
    double top_shear;        // Elastic force along the x axis.
    double top_torque;       // Elastic moment about the y axis.
};

// A unit cube with bonded end faces. Reuse one rig across all material samples.
class CompressionRig {
public:
    static constexpr int load_steps = 24;
    static constexpr int hold_steps = 24;
    static constexpr int held_until = load_steps + hold_steps;
    static constexpr int total_steps = held_until + 60;
    static constexpr double depth = 0.25;

    explicit CompressionRig(int cells = 4);
    [[nodiscard]] const std::shared_ptr<const TetMesh>& mesh() const { return mesh_; }
    [[nodiscard]] const std::vector<int>& fixed(int step) const;
    [[nodiscard]] double platen_height(int step) const;
    [[nodiscard]] StepReport advance(Solver& solver, int iterations, double tolerance = 0) const;
    [[nodiscard]] CompressionMetrics measure(const Solver& solver, const StepReport& report) const;

private:
    std::shared_ptr<const TetMesh> mesh_;
    std::vector<int> bottom_, both_;
    std::array<std::vector<int>, 4> sides_;
};

}  // namespace pd
