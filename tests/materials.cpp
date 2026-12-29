#include "checks.hpp"
#include "pd/compression.hpp"

#include <Eigen/Geometry>
#include <iostream>

namespace {

using checks::check_iterations;
using checks::expect_error;
using checks::require;
using Eigen::Matrix3d;
using Eigen::Vector3d;
using pd::Parameters;

Matrix3d diagonal(double x, double y, double z) {
    return Vector3d(x, y, z).asDiagonal();
}

void check_volume() {
    Parameters p;
    p.volume = {100, 1, 1};
    const auto F = diagonal(1.2, 1, 1);
    const auto t = pd::project_material(F, p);
    const auto expected = diagonal(1.14624449941219, 0.93403116609073, 0.93403116609073);
    require(t.volume.isApprox(expected, 1e-10) && std::abs(t.volume.determinant() - 1) < 1e-12,
            "Appendix A case 3");
    require(!t.volume_fallback && t.volume_iterations > 1, "unexpected inner failure");
    const double error = (t.volume - F).squaredNorm();
    require(std::abs(error - 0.011593427938144) < 1e-12 &&
            error < (F / std::cbrt(F.determinant()) - F).squaredNorm(), "volume projection distance");

    p.volume = {100, 0.96, 1.04};
    const Matrix3d shear = (Matrix3d() << 1,0.25,0, 0,1,0, 0,0,1).finished();
    const auto inside = pd::project_material(shear, p);
    require(inside.volume == shear && inside.volume_iterations == 0, "unnecessary volume solve");
    for (double scale : {0.9, 1.12}) {
        const auto r = pd::project_material(scale * Matrix3d::Identity(), p);
        const double j = scale < 1 ? 0.96 : 1.04;
        require(!r.volume_fallback && r.volume.isApprox(std::cbrt(j) * Matrix3d::Identity(), 1e-11),
                "wrong volume interval endpoint");
    }
    std::cout << "PASS  Case 3, projected stretches " << t.volume.diagonal().transpose()
              << ", distance squared " << error << ", inner steps " << t.volume_iterations << '\n';
}

void check_strain_and_frames() {
    Parameters p;
    p.strain = {7, 0.85, 1.15};
    p.volume = {9, 1, 1};
    const Matrix3d U = Eigen::AngleAxisd(0.54, Vector3d(1,2,-1).normalized()).toRotationMatrix();
    const Matrix3d V = Eigen::AngleAxisd(0.32, Vector3d(-1,1,4).normalized()).toRotationMatrix();
    const Matrix3d base = diagonal(1.34, 1.04, 0.62);
    const Matrix3d F = U * base * V.transpose();
    const auto targets = pd::project_material(F, p);
    const auto plain = pd::project_material(base, p);
    require(targets.strain.isApprox(U * diagonal(1.15,1.04,0.85) * V.transpose(), 1e-12),
            "strain clipping or direction");
    require(!targets.volume_fallback && targets.volume.isApprox(U * plain.volume * V.transpose(), 1e-10),
            "volume frame equivariance");
    require(pd::project_material(diagonal(1.02,1,0.97), p).strain == diagonal(1.02,1,0.97),
            "in-range strain changed");
    const auto reflected = pd::project_material(diagonal(1.1,1,-0.4), p);
    require(reflected.strain.isApprox(diagonal(1.1,1,0.85), 1e-12) &&
            std::abs(reflected.volume.determinant() - 1) < 1e-10, "reflected input");
    p.strain = {1,1,1};
    require(pd::project_material(F, p).strain.isApprox(targets.rotation, 1e-12),
            "unit stretch should produce rotation");
    const auto rigid = pd::project_material(U, p);
    require(rigid.energy_density(U, p) < 1e-24, "rigid energy");
}

void check_protection() {
    Parameters p;
    p.volume = {1, 1, 1};
    const auto flat = diagonal(2, 0, 0);
    const auto safe = pd::project_material(flat, p);
    require(safe.volume_fallback && safe.volume.isApprox(safe.rotation, 1e-12),
            "zero-gradient fallback");
    const auto previous = diagonal(2, std::sqrt(0.5), std::sqrt(0.5));
    const auto reused = pd::project_material(flat, p, &previous);
    require(reused.volume_fallback && reused.reused_volume && reused.volume == previous,
            "lost better feasible target");
    const auto invalid = pd::project_material(flat, p, &flat);
    require(!invalid.reused_volume && invalid.volume.isApprox(safe.volume), "reused invalid target");
    const auto near = pd::project_material(diagonal(1e-10,1e-11,1e-12), p);
    require(near.volume_fallback && std::abs(near.volume.determinant() - 1) < 1e-12,
            "near collapse");
    p.strain = {1, 1.2, 1.1};
    expect_error([&] { p.validate(); }, "reversed bounds");
    p.strain = {1, 0, 1.1};
    expect_error([&] { p.validate(); }, "zero lower bound");
    p.strain = {-1, 1, 1};
    expect_error([&] { p.validate(); }, "negative stiffness");
    p.strain = {1, 1, 1};
    p.volume.upper = std::numeric_limits<double>::infinity();
    expect_error([&] { p.validate(); }, "non-finite bounds");
}

// Single unit tet, prescribed origin and 1.2 R prediction. The diagonal for
// each free point is 4 + 2 + 4 + 6. Local targets are R, 1.1 R, R respectively.
void check_mixed_step() {
    pd::TetPositions X;
    X << 0,0,0, 1,0,0, 0,1,0, 0,0,1;
    const auto mesh = std::make_shared<const pd::TetMesh>(X, std::vector<pd::Tet>{{0,1,2,3}});
    const Matrix3d R = Eigen::AngleAxisd(0.8, Vector3d(1,1,0).normalized()).toRotationMatrix();
    const pd::TetPositions rotated = X * R.transpose();
    Parameters p{.time_step = 0.5, .density = 24, .stiffness = 12,
                 .strain = {24,0.9,1.1}, .volume = {36,1,1}};
    pd::Solver solver(mesh, p, {0});
    solver.reset({1.2 * rotated, pd::TetPositions::Zero()});
    pd::StepInput input;
    input.iterations = 1;
    const auto report = solver.step(input);
    check_iterations(report);
    const auto& it = report.iterations.front();
    require(solver.state().positions.isApprox(1.075 * rotated, 1e-11), "mixed step assembly");
    require(std::abs(it.after_local - 0.54) < 1e-11 && std::abs(it.after_global - 0.165) < 1e-11,
            "wrong mixed objective");
    require(report.volume_iterations > 0 && report.volume_fallbacks == 0, "unexpected volume diagnostics");
    p.volume.upper = 2;
    solver.prepare(p, {0});
    solver.reset({1.2 * rotated, pd::TetPositions::Zero()});
    (void)solver.step(input);
    require(solver.state().positions.isApprox(1.15 * rotated, 1e-11), "stale interval after prepare");
    p.strain.stiffness += 12;
    p.volume.stiffness -= 12;
    solver.prepare(p, {0});
    require(solver.factorizations() == 1, "unchanged total stiffness refactored");
    solver.reset({1.2 * rotated, pd::TetPositions::Zero()});
    (void)solver.step(input);
    require(solver.state().positions.isApprox(1.1375 * rotated, 1e-11), "stale redistributed weights");
    p.volume.stiffness += 1;
    solver.prepare(p, {0});
    require(solver.factorizations() == 2, "changed total stiffness reused");
    p.volume.lower = -0.1;
    expect_error([&]{ solver.prepare(p, {0}); }, "invalid volume interval accepted");
    require(solver.parameters().volume.lower == 1 && solver.factorizations() == 2, "failed prepare mutated state");

    p = Parameters{.stiffness = 0, .volume = {100,1,1}};
    pd::Solver pure(mesh, p);
    pd::TetPositions shear = X;
    shear(2,0) = 0.32;
    pure.reset({shear, pd::TetPositions::Zero()});
    check_iterations(pure.step());
    require(pure.state().positions.isApprox(shear, 1e-11), "isochoric shear changed by volume-only term");
    pure.reset({pd::TetPositions::Zero(), pd::TetPositions::Zero()});
    const auto collapse = pure.step(input);
    require(collapse.volume_fallbacks == 1 && collapse.volume_ratio > 0, "collapse fallback not reported");
    std::cout << "PASS  Mixed unit tet, energy " << it.after_local << " -> " << it.after_global
              << ", factor lifetime and volume-only shear\n";
}

void check_force() {
    const pd::CompressionRig rig(2);
    const auto& X = rig.mesh()->vertices();
    std::vector<int> all;
    for (int i = 0; i < X.rows(); ++i) all.push_back(i);
    pd::StepInput input;
    input.fixed_positions = X;
    input.fixed_positions.col(1) *= 0.75;
    for (double k : {0.0, 180.0}) {
        Parameters p;
        p.strain = {k, 0.85, 1.15};
        pd::Solver solver(rig.mesh(), p, all);
        const auto report = solver.step(input);
        const auto m = rig.measure(solver, report);
        require(std::abs(m.top_force - (15 + 0.1*k)) < 1e-11, "uniform compression restoring force");
        require(std::abs(m.min_stretch - 0.75) < 1e-12 && std::abs(m.volume_rms - 0.25) < 1e-12,
                "measured projected target in place of actual deformation");
    }
}

void check_compression() {
    const pd::CompressionRig rig(2);
    const auto samples = pd::compression_samples();
    std::array<pd::CompressionMetrics, 4> held;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        pd::Solver solver(rig.mesh(), samples[i].material, rig.fixed(1));
        double peak = 0;
        for (int n = 1; n <= rig.total_steps; ++n) {
            const auto report = rig.advance(solver, 5);
            check_iterations(report);
            require(report.nonpositive == 0 && report.volume_fallbacks == 0,
                    "compression inversion or volume failure");
            const auto m = rig.measure(solver, report);
            if (n <= rig.held_until) {
                require(std::abs(m.height - rig.platen_height(n)) < 1e-12, "wrong end-face motion");
                if (n == rig.held_until) held[i] = m;
            } else {
                peak = std::max(peak, m.height);
            }
        }
        require(peak > 1 && solver.factorizations() == 2, "no rebound or unexpected factorization");
    }
    require(held[1].mid_width > held[0].mid_width && held[1].volume_rms < held[0].volume_rms,
            "no lateral expansion or volume improvement");
    require(held[2].top_force > held[0].top_force && held[3].top_force > held[1].top_force,
            "strain term did not increase resistance");
}

}  // namespace

int main() {
    try {
        check_volume();
        check_strain_and_frames();
        check_protection();
        std::cout << "PASS  Strain limits, rotation equivariance, intervals and fallback\n";
        check_mixed_step();
        check_force();
        check_compression();
        std::cout << "PASS  Analytic force and four compression / rebound trials\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
