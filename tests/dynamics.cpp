#include "checks.hpp"

#include <Eigen/Geometry>
#include <array>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numbers>

namespace checks {
namespace {

using pd::Positions;
using Eigen::Vector3d;

auto cube(int n) {
    return std::make_shared<const pd::TetMesh>(
        pd::TetMesh::box({n,n,n}, {1,1,1}, {-0.5,0,-0.5}));
}

void check_motion() {
    const auto mesh = cube(2);
    pd::Solver solver(mesh, {.density = 2.5});
    const auto& X = mesh->vertices();
    const auto n = X.rows();
    const double h = solver.parameters().time_step;
    require(std::abs(solver.masses().sum() - 2.5) < 1e-12, "total mass");

    const auto R = Eigen::AngleAxisd(1.1, Vector3d(1,-2,3).normalized()).toRotationMatrix();
    const Positions rigid = (X * R.transpose()).rowwise() + Eigen::RowVector3d(2.5,3,-1);
    solver.reset({rigid, Positions::Zero(n,3)});
    for (int i = 0; i < 60; ++i) {
        const auto report = solver.step();
        check_iterations(report);
        require(std::abs(report.volume_ratio - 1) < 1e-11, "rigid volume drift");
    }
    const double drift = (solver.state().positions - rigid).rowwise().norm().maxCoeff();
    require(drift < 1e-10, "rigid drift");

    pd::StepInput input;
    input.gravity = {0,-9.81,0};
    solver.reset({X, Positions::Zero(n,3)});
    constexpr int steps = 60;
    for (int i = 1; i <= steps; ++i) {
        const auto report = solver.step(input);
        check_iterations(report);
        require(report.min_j > 1 - 1e-10 && report.nonpositive == 0, "free fall deformation");
    }
    const Vector3d dx = 0.5 * steps * (steps + 1) * h * h * input.gravity;
    const Vector3d v = steps * h * input.gravity;
    const auto& state = solver.state();
    const double fall_error = ((state.positions - X).rowwise() - dx.transpose()).rowwise().norm().maxCoeff();
    require(fall_error < 1e-10 && (state.velocities.rowwise() - v.transpose()).norm() < 1e-9,
            "backward Euler gravity trajectory");
    require(state.step == steps && solver.factorizations() == 1, "prediction or factor repeated");

    solver.reset({X, Positions::Zero(n,3)});
    input.gravity.setZero();
    input.forces = Positions::Zero(n,3);
    input.forces.row(0) << 0.3, -1.2, 0.4;
    const auto report = solver.step(input);
    check_iterations(report);
    const Eigen::RowVector3d momentum = solver.masses().transpose() * state.velocities;
    require(momentum.isApprox(h * input.forces.colwise().sum(), 1e-11), "external force impulse");
    std::cout << "PASS  60 steps, rigid drift = " << drift << ", free fall error = "
              << fall_error << ", impulse error = " << (momentum - h*input.forces.row(0)).norm() << '\n';
}

struct Clamps {
    std::vector<int> bottom, both;

    explicit Clamps(const Positions& X) {
        for (int i = 0; i < X.rows(); ++i) {
            if (X(i,1) == 0.0) bottom.push_back(i);
        }
        both = bottom;
        for (int i = 0; i < X.rows(); ++i) {
            if (X(i,1) == 1.0) both.push_back(i);
        }
    }

    Positions targets(const Positions& X, double strain, double angle) const {
        const auto R = Eigen::AngleAxisd(angle, Vector3d::UnitY()).toRotationMatrix();
        Positions targets(both.size(),3);
        for (std::size_t i = 0; i < both.size(); ++i) {
            targets.row(i) = X.row(both[i]);
            if (i >= bottom.size()) {
                targets.row(i) = X.row(both[i]) * R.transpose();
                targets(i,1) += strain;
            }
        }
        return targets;
    }

    double height(const Positions& q) const {
        double sum = 0.0;
        for (std::size_t i = bottom.size(); i < both.size(); ++i) sum += q(both[i],1);
        return sum / (both.size() - bottom.size());
    }
};

void check_release(std::ostream* csv) {
    const auto mesh = cube(4);
    const auto& X = mesh->vertices();
    const Clamps clamp(X);
    const pd::Parameters p;
    pd::Solver solver(mesh, p, clamp.both);
    const double prepare = solver.last_prepare_ms();
    double minimum = 1.0, peak = 0.0, lowest_height = 1.15;
    for (int step = 1; step <= 60; ++step) {
        pd::StepInput input;
        if (step <= 24) {
            const double phase = std::min(step, 20) * std::numbers::pi / 20.0;
            const double ramp = 0.5 * (1.0 - std::cos(phase));
            input.fixed_positions = clamp.targets(X, 0.15 * ramp, 0.35 * ramp);
        }
        if (step == 25) solver.prepare(p, clamp.bottom);
        const auto report = solver.step(input);
        check_iterations(report);
        const auto& q = solver.state().positions;
        const auto& ids = solver.fixed_vertices();
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (step <= 24) require(q.row(ids[i]) == input.fixed_positions.row(i), "drifting clamp");
            else require(q.row(ids[i]) == X.row(ids[i]), "released bottom");
        }
        require(solver.factorizations() == (step < 25 ? 1u : 2u), "factor count during drive");
        require(report.nonpositive == 0, "inverted element during drive");
        const double height = clamp.height(q);
        if (step > 24) lowest_height = std::min(lowest_height, height);
        minimum = std::min(minimum, report.min_j);
        peak = std::max(peak, report.volume_ratio);
        if (csv) {
            *csv << (step <= 20 ? "drive" : step <= 24 ? "hold" : "release")
                 << ",4," << step << ',' << report.iterations.size() << ',' << height << ','
                 << report.volume_ratio << ',' << report.min_j << ',' << report.nonpositive << ','
                 << report.iterations.back().relative_residual << ',' << report.iterations.back().relative_change
                 << ",," << report.local_ms << ',' << report.global_ms << ',' << report.total_ms
                 << ',' << (step == 1 ? prepare : step == 25 ? solver.last_prepare_ms() : 0) << '\n';
        }
    }
    require(peak > 1.1 && lowest_height < 1.02, "no volume change or no elastic recovery");
    std::cout << "PASS  Stretch / twist / release, min J = " << minimum << ", peak V/V0 = " << peak
              << ", minimum released height = " << lowest_height << ", 2 factorizations\n";
}

// Vary only the iteration budget. All runs see the same state, prescribed motion
// and prediction. The reference is the converged discrete step, not physical truth.
void check_convergence(int n, std::ostream* csv) {
    const auto mesh = cube(n);
    const auto& X = mesh->vertices();
    const Clamps clamp(X);
    pd::Solver solver(mesh, {}, clamp.both);
    const pd::State initial = solver.state();
    pd::StepInput input;
    input.fixed_positions = clamp.targets(X, 0.08, 0.14);
    input.tolerance = 1e-12;
    input.iterations = 400;
    const auto reference = solver.step(input);
    require(reference.converged && reference.nonpositive == 0, "reference failed");
    check_iterations(reference);
    const Positions converged = solver.state().positions;
    const auto nf = X.rows() - clamp.both.size();

    const auto record = [&](const char* name, const pd::StepReport& r, double rms, double prepare) {
        const auto& it = r.iterations.back();
        if (csv) {
            *csv << name << ',' << n << ",1," << r.iterations.size() << ',' << clamp.height(solver.state().positions)
                 << ',' << r.volume_ratio << ',' << r.min_j << ',' << r.nonpositive << ','
                 << it.relative_residual << ',' << it.relative_change << ',' << rms << ',' << r.local_ms
                 << ',' << r.global_ms << ',' << r.total_ms << ',' << prepare << '\n';
        }
        std::cout << "  " << r.iterations.size() << " iterations, RMS = " << rms
                  << ", change = " << it.relative_change << ", residual = " << it.relative_residual
                  << ", step = " << r.total_ms << " ms\n";
    };
    std::cout << "Cube " << n << "^3, " << X.rows() << " vertices, " << mesh->elements().size()
              << " tets, prepare = " << solver.last_prepare_ms() << " ms\n";
    record("reference", reference, 0.0, solver.last_prepare_ms());
    input.tolerance = 0.0;
    double previous = std::numeric_limits<double>::infinity();
    for (int budget : {1, 2, 5, 10, 20}) {
        input.iterations = budget;
        std::array<pd::StepReport, 5> samples;
        for (auto& report : samples) {
            solver.reset(initial);
            report = solver.step(input);
            require(report.iterations.size() == std::size_t(budget) && report.nonpositive == 0,
                    "incorrect iteration count or inverted element");
            check_iterations(report);
        }
        std::sort(samples.begin(), samples.end(), [](const auto& a, const auto& b) {
            return a.total_ms < b.total_ms;
        });
        const double rms = std::sqrt((solver.state().positions - converged).squaredNorm() / nf);
        require(rms < previous, "RMS did not decrease for this benchmark");
        previous = rms;
        record("budget", samples[2], rms, 0.0);
    }
    require(solver.factorizations() == 1, "iteration budget changed factorization");
    std::cout << "PASS  Convergence against same-step reference\n";
}

}  // namespace

void check_dynamics(const char* csv_path) {
    std::ofstream file;
    if (csv_path) {
        file.open(csv_path);
        if (!file) throw std::runtime_error(std::string("Cannot open CSV output at ") + csv_path);
        file.exceptions(std::ios::failbit | std::ios::badbit);
        file << std::setprecision(15)
             << "case,cells_per_axis,step,iterations,top_y,volume_ratio,min_j,nonpositive,"
                "linear_residual,relative_change,free_rms,local_ms,global_ms,total_ms,prepare_ms\n";
    }
    check_motion();
    check_release(csv_path ? &file : nullptr);
    check_convergence(4, csv_path ? &file : nullptr);
    check_convergence(8, csv_path ? &file : nullptr);
    if (csv_path) file.close();
}

}  // namespace checks
