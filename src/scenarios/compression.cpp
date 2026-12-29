#include "pd/compression.hpp"

#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <set>
#include <utility>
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

namespace {
std::shared_ptr<const TetMesh> reference_cube(int cells) {
    if (cells < 2 || cells % 2 != 0) throw std::invalid_argument("Need a mid-plane of vertices");
    return std::make_shared<const TetMesh>(
        TetMesh::box({cells,cells,cells}, {1,1,1}, {-0.5,0,-0.5}));
}
}

CompressionRig::CompressionRig(int cells) : CompressionRig(reference_cube(cells)) {}

CompressionRig::CompressionRig(std::shared_ptr<const TetMesh> mesh) : mesh_(std::move(mesh)) {
    if (!mesh_) throw std::invalid_argument("Null specimen");
    const auto& X = mesh_->vertices();
    const Eigen::Vector3d low=X.colwise().minCoeff(), high=X.colwise().maxCoeff();
    extents_=high-low;
    constexpr double eps=1e-8;
    if (std::abs(low.y())>eps || std::abs(high.y()-1)>eps ||
        std::abs(low.x()+high.x())>eps || std::abs(low.z()+high.z())>eps) {
        throw std::invalid_argument("Expected a centered unit-height specimen");
    }

    // Only boundary nodes can be gripped. Prefer exact caps. A pointed end
    // without a flat patch can also recruit nearby nodes within 8% of the height.
    caps_.assign(X.rows(),0);
    std::set<int> surface;
    std::set<std::pair<int,int>> probes;
    for (const auto& face:mesh_->boundary()) {
        for (int k=0;k<3;++k) {
            int a=face.vertices[k], b=face.vertices[(k+1)%3];
            surface.insert(a);
            if (std::abs(X(a,1)-0.5)<=eps) probes.emplace(a,a);
            if (X(a,1)>X(b,1)) std::swap(a,b);
            if (X(a,1)<0.5-eps && X(b,1)>0.5+eps) probes.emplace(a,b);
        }
    }
    double top_y=0, bottom_y=0;
    std::vector<int> upper;
    for (int side:{-1,1}) {
        const double plane=side==1 ? 1.0 : 0.0;
        const int n=std::count_if(surface.begin(),surface.end(),
            [&](int i){return std::abs(X(i,1)-plane)<=eps;});
        const double band=n>=3 ? eps : 0.08;
        for (int i:surface) {
            if (std::abs(X(i,1)-plane)>band) continue;
            caps_[i]=side;
            if (side<0) { bottom_.push_back(i); bottom_y+=X(i,1); }
            else { upper.push_back(i); top_y+=X(i,1); }
        }
    }
    if (bottom_.empty() || upper.empty()) throw std::invalid_argument("No usable clamp patches");
    both_=bottom_;
    both_.insert(both_.end(),upper.begin(),upper.end());
    separation_=top_y/upper.size()-bottom_y/bottom_.size();
    // Aim at the top vertex closest to the central axis. In particular a
    // center hole must not leave the indenter pressing into empty space.
    double best=std::numeric_limits<double>::infinity();
    for (const int i:upper) if (std::abs(X(i,1)-1)<=eps) {
        const double d=X(i,0)*X(i,0)+X(i,2)*X(i,2);
        if (d<best) { best=d; tip_=X.row(i); }
    }
    if (best<=0.01) tip_=Eigen::Vector3d(0,1,0);

    // Intersect the rest surface with y=1/2 and store material coordinates.
    // A section need not contain any vertices and may consist of several loops.
    std::vector<Probe> section;
    Eigen::Vector3d lo=high,hi=low;
    for (const auto& [a,b]:probes) {
        const double t=a==b ? 0.0 : (0.5-X(a,1))/(X(b,1)-X(a,1));
        const Eigen::Vector3d pos=(1-t)*X.row(a)+t*X.row(b);
        section.push_back({a,b,t});
        lo=lo.cwiseMin(pos);
        hi=hi.cwiseMax(pos);
    }
    span_x_=hi.x()-lo.x();
    span_z_=hi.z()-lo.z();
    if (span_x_<=eps || span_z_<=eps) throw std::invalid_argument("Degenerate middle section");
    for (const auto& [a,b,t]:section) {
        for (int axis:{0,2}) {
            const double v=(1-t)*X(a,axis)+t*X(b,axis);
            if (v<=lo[axis]+eps) sides_[axis].push_back({a,b,t});
            if (v>=hi[axis]-eps) sides_[axis+1].push_back({a,b,t});
        }
    }
}

Gauges CompressionRig::gauges(const Positions& q) const {
    if (q.rows()!=mesh_->vertices().rows()) throw std::invalid_argument("Gauge size mismatch");
    double top_y=0, bottom_y=0;
    for (int id:bottom_) bottom_y+=q(id,1);
    for (std::size_t i=bottom_.size(); i<both_.size(); ++i) top_y+=q(both_[i],1);
    top_y/=both_.size()-bottom_.size();
    bottom_y/=bottom_.size();
    const auto mean = [&](int side, int axis) {
        double sum = 0;
        for (const auto& [a,b,t]:sides_[side]) sum+=(1-t)*q(a,axis)+t*q(b,axis);
        return sum/sides_[side].size();
    };
    // Keep the original left-to-right accumulation on the reference cube.
    const double width=0.5*(mean(1,0)/span_x_-mean(0,0)/span_x_
                          + mean(3,2)/span_z_-mean(2,2)/span_z_);
    return {(top_y-bottom_y)/separation_,width,top_y};
}

const std::vector<int>& CompressionRig::fixed(int step) const {
    return step <= held_until ? both_ : bottom_;
}

double CompressionRig::platen_height(int step) const {
    if (step < 0 || step > held_until) throw std::out_of_range("Platen outside driven motion");
    const double angle = std::numbers::pi * std::min(step, load_steps) / load_steps;
    return 1.0 - 0.5 * depth * (1.0 - std::cos(angle));
}

double CompressionRig::load_fraction(int step) const {
    // 从参考压板高度求归一化行程，保持与已记录的方块实验完全相同的浮点运算顺序。
    return (1.0 - platen_height(step)) / depth;
}

StepReport CompressionRig::advance(Solver& solver, int iterations, double tolerance,
                                   bool guard_orientation, ClampMotion motion) const {
    if (&solver.mesh() != mesh_.get()) throw std::invalid_argument("Rig and solver meshes differ");
    if (solver.state().step >= total_steps) throw std::out_of_range("Compression trial finished");
    const int step = static_cast<int>(solver.state().step) + 1;
    const auto& ids = fixed(step);
    if (solver.fixed_vertices() != ids) solver.prepare(solver.parameters(), ids);
    StepInput input;
    input.iterations = iterations;
    input.tolerance = tolerance;
    input.guard_orientation = guard_orientation;
    // 目标位置始终从静止构形计算，避免把绝对位移逐帧累加。释放后只保留下夹具。
    const double u = step <= held_until ? load_fraction(step) : 0.0;
    const double angle = u * motion.twist_degrees * std::numbers::pi / 180;
    const Eigen::Matrix3d rotation =
        Eigen::AngleAxisd(angle, Eigen::Vector3d::UnitY()).toRotationMatrix();
    input.fixed_positions.resize(ids.size(), 3);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        Eigen::Vector3d p = mesh_->vertices().row(ids[i]);
        if (top(ids[i])) {
            if (angle != 0.0) p = rotation * p;
            p.y() += motion.vertical_ratio * u * separation_;
            p.x() += motion.shear * u;
        }
        input.fixed_positions.row(i) = p.transpose();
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
    const auto span = gauges(q);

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
            if (top(element.vertices[i])) {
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
    return {span.height, span.width, min_stretch, max_stretch, std::sqrt(sum / mesh_->volume()),
            top_force, shear, torque, span.top_y};
}

}  // namespace pd
