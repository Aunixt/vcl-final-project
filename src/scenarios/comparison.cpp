#include "pd/comparison.hpp"

#include <Eigen/Geometry>
#include <chrono>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace pd {

Comparison::Comparison() : Comparison(CompressionRig{}) {}

Comparison::Comparison(CompressionRig rig)
    : Comparison(std::move(rig),{compression_samples()[0].material,compression_samples()[1].material},
                 Scene::compression,Loading{}) {}

Comparison::Comparison(CompressionRig rig,const std::array<Parameters,2>& materials,
                       Scene scene,const Loading& loading)
    : rig_(std::move(rig)), loading_(loading) {
    const bool both=scene!=Scene::drop && scene!=Scene::indentation && scene!=Scene::free_drag;
    const std::vector<int> fixed=scene==Scene::drop ? std::vector<int>{} :
                                 rig_.fixed(both ? 1 : rig_.total_steps);
    for (int i=0;i<2;++i) {
        solvers_[i]=std::make_unique<Solver>(rig_.mesh(),materials[i],fixed);
    }
    reset(scene);
}

void Comparison::replace_mesh(CompressionRig rig) {
    // Prepare both systems first. Invalid geometry or failed factorizations
    // leave the running trial, history and drag completely untouched.
    Comparison next(std::move(rig),{solver(0).parameters(),solver(1).parameters()},scene_,loading_);
    *this=std::move(next);
}

bool Comparison::finished() const {
    return scene_ != Scene::free_drag && latest().step >= rig_.total_steps;
}

void Comparison::set_loading(const Loading& p) {
    if (!(p.compression >= 0 && p.compression <= 0.35 && p.stretch >= 0 && p.stretch <= 0.35 &&
          p.shear >= 0 && p.shear <= 0.5 && p.twist_degrees >= 0 && p.twist_degrees <= 60 &&
          p.drop_height >= 0 && p.drop_height <= 0.6 && std::abs(p.horizontal_speed)<=0.5 &&
          p.restitution >= 0 && p.restitution <= 1 && p.friction >= 0 && p.friction <= 1 &&
          p.indentation >= 0 && p.indentation <= 0.25)) {
        throw std::invalid_argument("Loading parameters outside the demo ranges");
    }
    loading_ = p;
    reset(scene_);
}

Collider Comparison::obstacle(int step) const {
    if (!collision_scene()) throw std::logic_error("This scene has no obstacle");
    Collider object;
    object.friction = loading_.friction;
    if (scene_==Scene::drop) {
        object.restitution = loading_.restitution;
    } else {
        // Smooth loading, dwell and withdrawal of the rigid indenter.
        const int n = step<=rig_.held_until ? step :
                      std::max(0,rig_.load_steps-(step-rig_.held_until));
        const double u = (1.0-rig_.platen_height(n))/rig_.depth;
        object.shape = Collider::Shape::sphere;
        object.radius = 0.38;
        object.origin = rig_.tip();
        object.origin.y() = 1 + object.radius + 0.10 - (0.10+loading_.indentation)*u;
    }
    return object;
}

void Comparison::reset(Scene scene) {
    release();
    trial_scene_ = scene;
    scene_ = scene;
    State initial{mesh().vertices(), Positions::Zero(mesh().vertices().rows(),3)};
    const bool clamped = !collision_scene() && scene!=Scene::free_drag;
    std::vector<int> fixed = rig_.fixed(clamped ? 1 : rig_.total_steps);
    if (scene==Scene::drop) {
        fixed.clear();
        // A slight tilt produces progressive contact instead of simultaneous impact.
        const Eigen::Matrix3d R = Eigen::AngleAxisd(0.09,Eigen::Vector3d::UnitZ()).toRotationMatrix();
        initial.positions = mesh().vertices()*R.transpose();
        initial.positions.col(1).array() += loading_.drop_height - initial.positions.col(1).minCoeff();
        initial.velocities.col(0).setConstant(loading_.horizontal_speed);
    }
    for (int i = 0; i < 2; ++i) {
        auto& s = *solvers_[i];
        s.prepare(s.parameters(),fixed);
        s.reset(initial);
        contacts_[i] = {};
        volumes_[i] = Eigen::VectorXd::Ones(mesh().elements().size());
    }
    history_.assign(1, Observation{});
    if (scene==Scene::drop) {
        const auto span=rig_.gauges(initial.positions);
        for (auto& reading : history_.back().samples) {
            reading.height = span.top_y;
            reading.width = span.width;
        }
    }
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
        if (scene_==Scene::drop || !rig_.bottom(ids[k])) free_weight += w[k];
    }
    if (free_weight < 0.1) return false;
    // The upper clamp is released without resetting the current deformation.
    if (!collision_scene()) scene_ = Scene::free_drag;
    grab_ = Grab{sample, face, w, linked, {point(0, face, w), point(1, face, w)}};
    return true;
}

void Comparison::move(const Eigen::Vector3d& offset) {
    if (!grab_ || !offset.allFinite()) return;
    grab_->offset = offset;
    constexpr double max_length = 0.42;
    if (offset.norm() > max_length) grab_->offset *= max_length / offset.norm();
}

StepReport Comparison::drive(Solver& solver, int iterations) {
    if (scene_ == Scene::compression && loading_.compression == rig_.depth) {
        return rig_.advance(solver,iterations,0,loading_.guard_orientation);
    }
    const int n = static_cast<int>(solver.state().step)+1;
    const auto& ids = rig_.fixed(n);
    if (solver.fixed_vertices()!=ids) solver.prepare(solver.parameters(),ids);
    StepInput input;
    input.iterations = iterations;
    input.guard_orientation = loading_.guard_orientation;
    if (n <= rig_.held_until) {
        const double u = (1.0-rig_.platen_height(n))/rig_.depth;
        const Eigen::Matrix3d R = Eigen::AngleAxisd(u*loading_.twist_degrees*std::numbers::pi/180,
                                                    Eigen::Vector3d::UnitY()).toRotationMatrix();
        input.fixed_positions.resize(ids.size(),3);
        for (std::size_t i=0; i<ids.size(); ++i) {
            Eigen::Vector3d p = mesh().vertices().row(ids[i]);
            if (rig_.top(ids[i])) {
                if (scene_==Scene::compression) p.y() -= loading_.compression*u*rig_.separation();
                if (scene_==Scene::stretch) p.y() += loading_.stretch*u*rig_.separation();
                if (scene_==Scene::shear) p.x() += loading_.shear*u;
                if (scene_==Scene::twist) p = R*p;
            }
            input.fixed_positions.row(i) = p.transpose();
        }
    }
    return solver.step(input);
}

void Comparison::advance(int iterations) {
    if (finished()) throw std::out_of_range("End of loading trial");
    const auto start = std::chrono::steady_clock::now();
    std::array<State,2> saved{solver(0).state(), solver(1).state()};
    std::array<StepReport,2> reports;
    Observation observation;
    observation.step = latest().step + 1;
    try {
        for (int i = 0; i < 2; ++i) {
            auto& s = *solvers_[i];
            auto& r = reports[i];
            if (!collision_scene() && scene_!=Scene::free_drag) {
                r = drive(s,iterations);
            } else {
                const auto& bottom = rig_.fixed(rig_.total_steps);
                if (scene_!=Scene::drop && s.fixed_vertices() != bottom) s.prepare(s.parameters(), bottom);
                StepInput input;
                input.iterations = iterations;
                input.guard_orientation = loading_.guard_orientation;
                if (collision_scene()) {
                    const int n = static_cast<int>(latest().step);
                    input.collider = obstacle(n);
                    input.collider->velocity = (obstacle(n+1).origin-input.collider->origin)/s.parameters().time_step;
                    if (scene_==Scene::drop) input.gravity.y() = -9.81;
                }
                if (grab_ && (grab_->sample == i || grab_->linked)) {
                    input.drag = SurfaceDrag{grab_->face, grab_->weights, grab_->origin[i] + grab_->offset};
                }
                r = s.step(input);
            }
            const auto m = rig_.measure(s, r);
            observation.samples[i] = {r.volume_ratio, scene_==Scene::drop ? m.top_y : m.height,
                                      m.mid_width, m.top_force, r.min_j,
                                      r.nonpositive, r.volume_fallbacks, r.contact.normal_force,
                                      static_cast<int>(r.contact.points.size()),r.contact.penetration,
                                      r.contact.free_penetration,m.top_shear,m.top_torque,r.corrections,r.raw_min_j};
        }
    } catch (...) {
        // Never publish a frame comparing two different instants.
        for (int i = 0; i < 2; ++i) solvers_[i]->reset(std::move(saved[i]));
        throw;
    }
    for (int i=0; i<2; ++i) {
        volumes_[i] = std::move(reports[i].volume_ratios);
        contacts_[i] = std::move(reports[i].contact);
    }
    history_.push_back(observation);
    if (history_.size() > window + 1) history_.pop_front();
    elapsed_ms_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

}  // namespace pd
