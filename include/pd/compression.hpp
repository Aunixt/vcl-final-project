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
    double height;           // Relative clamp separation.
    double mid_width;        // Mean of relative spans in x and z at the material mid-plane.
    double min_stretch;
    double max_stretch;
    double volume_rms;       // RMS of J - 1, weighted by rest volume.
    double top_force;        // Upward elastic force on the original top nodes.
    double top_shear;        // Elastic force along the x axis.
    double top_torque;       // Elastic moment about the y axis.
    double top_y;            // Absolute vertical position of the upper clamp's material points.
};

struct Gauges {
    double height, width, top_y;
};

// 上夹具的目标运动。竖向位移以初始夹距为单位，沿 X 的位移用模型单位。
struct ClampMotion {
    double vertical_ratio = 0;
    double shear = 0;
    double twist_degrees = 0;
};

// Supports both the reference cube and a normalized specimen of arbitrary topology.
class CompressionRig {
public:
    static constexpr int load_steps = 24;
    static constexpr int hold_steps = 24;
    static constexpr int held_until = load_steps + hold_steps;
    static constexpr int withdrawn_at = held_until + load_steps;
    static constexpr int total_steps = held_until + 60;
    static constexpr double depth = 0.25;

    explicit CompressionRig(int cells = 4);
    explicit CompressionRig(std::shared_ptr<const TetMesh> mesh);
    [[nodiscard]] bool top(int i) const { return caps_.at(i) == 1; }
    [[nodiscard]] bool bottom(int i) const { return caps_.at(i) == -1; }
    [[nodiscard]] double separation() const { return separation_; }
    [[nodiscard]] Gauges gauges(const Positions& q) const;
    [[nodiscard]] const Eigen::Vector3d& extents() const { return extents_; }
    [[nodiscard]] const Eigen::Vector3d& tip() const { return tip_; }
    [[nodiscard]] const std::shared_ptr<const TetMesh>& mesh() const { return mesh_; }
    [[nodiscard]] const std::vector<int>& fixed(int step) const;
    [[nodiscard]] double platen_height(int step) const;
    [[nodiscard]] double load_fraction(int step) const;
    // 批量实验默认压缩 25%。交互场景只替换目标运动，沿用相同的夹持与释放时序。
    [[nodiscard]] StepReport advance(Solver& solver, int iterations, double tolerance = 0,
                                     bool guard_orientation = false,
                                     ClampMotion motion = {.vertical_ratio = -depth}) const;
    [[nodiscard]] CompressionMetrics measure(const Solver& solver, const StepReport& report) const;

private:
    std::shared_ptr<const TetMesh> mesh_;
    std::vector<int> bottom_, both_;
    struct Probe { int a,b; double t; };
    std::vector<int> caps_;
    std::array<std::vector<Probe>,4> sides_;
    Eigen::Vector3d extents_, tip_ = Eigen::Vector3d::Zero();
    double separation_=1, span_x_=1, span_z_=1;
};

}  // namespace pd
