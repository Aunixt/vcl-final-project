#include "pd/comparison.hpp"

#include <chrono>
#include <stdexcept>

namespace pd {

Comparison::Comparison() {
    const auto samples = compression_samples();
    for (int i = 0; i < 2; ++i) {
        solvers_[i] = std::make_unique<Solver>(rig_.mesh(), samples[i].material, rig_.fixed(1));
    }
    reset(Scene::compression);
}

bool Comparison::finished() const {
    return scene_ == Scene::compression && latest().step >= rig_.total_steps;
}

void Comparison::reset(Scene scene) {
    release();
    scene_ = scene;
    for (int i = 0; i < 2; ++i) {
        auto& s = *solvers_[i];
        s.prepare(s.parameters(), rig_.fixed(scene == Scene::compression ? 1 : rig_.total_steps));
        s.reset({mesh().vertices(), Positions::Zero(mesh().vertices().rows(), 3)});
        volumes_[i] = Eigen::VectorXd::Ones(mesh().elements().size());
    }
    history_.assign(1, Observation{});
    elapsed_ms_ = 0;
}

void Comparison::configure(int sample, const Parameters& p) {
    if (p.time_step != solver(1 - sample).parameters().time_step) {
        throw std::invalid_argument("Samples must share a time step");
    }
    auto& s = *solvers_.at(sample);
    s.prepare(p, s.fixed_vertices());
    reset(scene_);
}

Eigen::Vector3d Comparison::point(int sample, int face, const Eigen::Vector3d& w) const {
    const auto& ids = mesh().boundary().at(face).vertices;
    const auto& q = solver(sample).state().positions;
    Eigen::Vector3d p = Eigen::Vector3d::Zero();
    for (int k = 0; k < 3; ++k) p += w[k] * q.row(ids[k]).transpose();
    return p;
}

bool Comparison::pick(int sample, int face, const Eigen::Vector3d& w, bool linked) {
    if (sample < 0 || sample >= 2 || face < 0 || std::size_t(face) >= mesh().boundary().size() ||
        !w.allFinite() || w.minCoeff() < 0 || std::abs(w.sum() - 1) > 1e-10) return false;
    const auto& ids = mesh().boundary()[face].vertices;
    double free_weight = 0;
    for (int k = 0; k < 3; ++k) {
        if (mesh().vertices()(ids[k], 1) > 0) free_weight += w[k];
    }
    if (free_weight < 0.1) return false;
    // The upper clamp is released without resetting the current deformation.
    scene_ = Scene::free_drag;
    grab_ = Grab{sample, face, w, linked, {point(0, face, w), point(1, face, w)}};
    return true;
}

void Comparison::move(const Eigen::Vector3d& offset) {
    if (!grab_ || !offset.allFinite()) return;
    grab_->offset = offset;
    constexpr double max_length = 0.42;
    if (offset.norm() > max_length) grab_->offset *= max_length / offset.norm();
}

void Comparison::advance(int iterations) {
    if (finished()) throw std::out_of_range("End of compression trial");
    const auto start = std::chrono::steady_clock::now();
    std::array<State,2> saved{solver(0).state(), solver(1).state()};
    std::array<StepReport,2> reports;
    Observation observation;
    observation.step = latest().step + 1;
    try {
        for (int i = 0; i < 2; ++i) {
            auto& s = *solvers_[i];
            auto& r = reports[i];
            if (scene_ == Scene::compression) {
                r = rig_.advance(s, iterations);
            } else {
                const auto& bottom = rig_.fixed(rig_.total_steps);
                if (s.fixed_vertices() != bottom) s.prepare(s.parameters(), bottom);
                StepInput input;
                input.iterations = iterations;
                if (grab_ && (grab_->sample == i || grab_->linked)) {
                    input.drag = SurfaceDrag{grab_->face, grab_->weights, grab_->origin[i] + grab_->offset};
                }
                r = s.step(input);
            }
            const auto m = rig_.measure(s, r);
            observation.samples[i] = {r.volume_ratio, m.height, m.mid_width, m.top_force, r.min_j,
                                      r.nonpositive, r.volume_fallbacks};
        }
    } catch (...) {
        // Never publish a frame comparing two different instants.
        for (int i = 0; i < 2; ++i) solvers_[i]->reset(std::move(saved[i]));
        throw;
    }
    for (int i = 0; i < 2; ++i) volumes_[i] = std::move(reports[i].volume_ratios);
    history_.push_back(observation);
    if (history_.size() > window + 1) history_.pop_front();
    elapsed_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace pd
