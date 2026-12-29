#pragma once

#include "pd/compression.hpp"

#include <deque>

namespace pd {

struct Reading {
    double volume = 1;
    double height = 1;
    double width = 1;
    double force = 0;
    double min_j = 1;
    int inverted = 0;
    std::size_t fallbacks = 0;
};

struct Observation {
    std::uint64_t step = 0;
    std::array<Reading, 2> samples;
};

enum class Scene { compression, free_drag };

struct Grab {
    int sample;
    int face;
    Eigen::Vector3d weights;
    bool linked;
    std::array<Eigen::Vector3d, 2> origin;
    Eigen::Vector3d offset = Eigen::Vector3d::Zero();
};

// UI-independent time line. Both samples share geometry, never positions.
class Comparison {
public:
    Comparison();
    static constexpr int window = 180;
    [[nodiscard]] const Solver& solver(int i) const { return *solvers_.at(i); }
    [[nodiscard]] const TetMesh& mesh() const { return *rig_.mesh(); }
    [[nodiscard]] const Eigen::VectorXd& volumes(int i) const { return volumes_.at(i); }
    [[nodiscard]] const std::deque<Observation>& history() const { return history_; }
    [[nodiscard]] const Observation& latest() const { return history_.back(); }
    [[nodiscard]] Scene scene() const { return scene_; }
    [[nodiscard]] const std::optional<Grab>& grab() const { return grab_; }
    [[nodiscard]] bool finished() const;
    [[nodiscard]] double elapsed_ms() const { return elapsed_ms_; }
    [[nodiscard]] Eigen::Vector3d point(int sample, int face, const Eigen::Vector3d& weights) const;

    void reset(Scene scene);
    void configure(int sample, const Parameters& parameters);
    void advance(int iterations);
    bool pick(int sample, int face, const Eigen::Vector3d& weights, bool linked);
    void move(const Eigen::Vector3d& offset);
    void release() { grab_.reset(); }

private:
    CompressionRig rig_;
    std::array<std::unique_ptr<Solver>, 2> solvers_;
    std::array<Eigen::VectorXd, 2> volumes_;
    std::deque<Observation> history_;
    Scene scene_ = Scene::compression;
    std::optional<Grab> grab_;
    double elapsed_ms_ = 0;
};

}  // namespace pd
