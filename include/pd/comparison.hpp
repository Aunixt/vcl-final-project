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
    double contact_force = 0;
    int contacts = 0;
    double penetration = 0;
    double free_penetration = 0;
    double shear = 0;
    double torque = 0;
    int corrections = 0;
    double raw_min_j = 1;
};

struct Observation {
    std::uint64_t step = 0;
    std::array<Reading, 2> samples;
};

enum class Scene { compression, stretch, shear, twist, drop, indentation, free_drag };

struct Loading {
    double compression = CompressionRig::depth;
    double stretch = 0.22;
    double shear = 0.35;
    double twist_degrees = 40;
    double drop_height = 0.36;
    double horizontal_speed = 0.20;
    double restitution = 0.15;
    double friction = 0.4;
    double indentation = 0.20;
    bool guard_orientation = true;
    bool operator==(const Loading&) const = default;
};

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
    explicit Comparison(CompressionRig rig);
    [[nodiscard]] const CompressionRig& rig() const { return rig_; }
    void replace_mesh(CompressionRig rig);
    static constexpr int window = 180;
    [[nodiscard]] const Solver& solver(int i) const { return *solvers_.at(i); }
    [[nodiscard]] const TetMesh& mesh() const { return *rig_.mesh(); }
    [[nodiscard]] const Eigen::VectorXd& volumes(int i) const { return volumes_.at(i); }
    [[nodiscard]] const std::deque<Observation>& history() const { return history_; }
    [[nodiscard]] const Observation& latest() const { return history_.back(); }
    // 拖动可松开上夹具并进入自由模式。历史曲线仍使用本轮试验开始时的测量轴。
    [[nodiscard]] Scene trial_scene() const { return trial_scene_; }
    [[nodiscard]] Scene scene() const { return scene_; }
    [[nodiscard]] bool collision_scene() const { return scene_==Scene::drop || scene_==Scene::indentation; }
    [[nodiscard]] const Loading& loading() const { return loading_; }
    [[nodiscard]] const ContactReport& contact(int i) const { return contacts_.at(i); }
    [[nodiscard]] Collider obstacle(int step) const;
    [[nodiscard]] const std::optional<Grab>& grab() const { return grab_; }
    [[nodiscard]] bool finished() const;
    [[nodiscard]] double elapsed_ms() const { return elapsed_ms_; }
    [[nodiscard]] Eigen::Vector3d point(int sample, int face, const Eigen::Vector3d& weights) const;

    void reset(Scene scene);
    void set_loading(const Loading& settings);
    void configure(int sample, const Parameters& parameters);
    void advance(int iterations);
    bool pick(int sample, int face, const Eigen::Vector3d& weights, bool linked);
    void move(const Eigen::Vector3d& offset);
    void release() { grab_.reset(); }

private:
    Comparison(CompressionRig rig, const std::array<Parameters,2>& materials,
               Scene scene, const Loading& loading);
    CompressionRig rig_;
    std::array<std::unique_ptr<Solver>, 2> solvers_;
    std::array<Eigen::VectorXd, 2> volumes_;
    std::array<ContactReport,2> contacts_;
    Loading loading_;
    std::deque<Observation> history_;
    Scene trial_scene_ = Scene::compression;
    Scene scene_ = Scene::compression;
    std::optional<Grab> grab_;
    double elapsed_ms_ = 0;
    [[nodiscard]] ClampMotion clamp_motion() const;
};

}  // namespace pd
