#include "checks.hpp"

#include <Eigen/Geometry>
#include <array>
#include <iostream>
#include <string_view>

namespace {

using checks::check_iterations;
using checks::expect_error;
using checks::require;
using pd::Positions;
using pd::TetMesh;
using pd::TetPositions;
using pd::RestTet;
using Eigen::Matrix3d;
using Eigen::Vector3d;

// Case 1. A skew reference element detects inverse/transpose mistakes.
void check_reference_geometry() {
    TetPositions X, Q;
    X << 0,0,0,   2,0,0,   1,1,0,   0,0,1;
    Q << 3,1,-2,  3,3,-2,  2,2,-2,  3,1,-1;
    Matrix3d R;
    R << 0,-1,0,  1,0,0,  0,0,1;

    const auto tet = RestTet::from_positions(X);
    require(std::abs(tet.volume - 1.0 / 3.0) < 1e-12, "rest volume");
    require(tet.deformation_gradient(X).isIdentity(1e-12), "rest pose");
    require(tet.deformation_gradient(Q).isApprox(R, 1e-12), "rigid motion");
    require(RestTet::from_positions(1e-6 * X).deformation_gradient(1e-6 * Q).isApprox(R, 1e-12),
            "unit conversion");

    for (int i = 0; i < 2; ++i) {
        TetPositions invalid = X;
        if (i == 0) invalid.row(3) = invalid.row(2);
        else invalid.row(1).swap(invalid.row(2));
        try {
            (void)RestTet::from_positions(invalid);
        } catch (const std::invalid_argument&) {
            continue;
        }
        throw std::runtime_error("accepted a collapsed or reversed rest element");
    }
}

void check_projection() {
    const auto R = Eigen::AngleAxisd(0.63, Vector3d(1, 2, -3).normalized()).toRotationMatrix();
    const Matrix3d F = R * Vector3d(0.7, 1.3, 2.4).asDiagonal();
    require(pd::project_rotation(F).isApprox(R, 1e-12), "polar rotation");
    const Matrix3d reflected = R * Vector3d(-0.7, 1.3, 2.4).asDiagonal();
    require(pd::project_rotation(reflected).isApprox(R, 1e-12), "wrong reflection correction");
    const auto collapsed = pd::project_rotation(Matrix3d::Zero());
    require(std::abs(collapsed.determinant() - 1) < 1e-12 &&
            (collapsed.transpose() * collapsed).isIdentity(1e-12), "invalid rank-zero rotation");
}

void check_box(const Eigen::Vector3i& cells, const Vector3d& size) {
    const Vector3d origin(-0.25, 1.5, 3.0);
    const auto mesh = TetMesh::box(cells, size, origin);
    const auto& X = mesh.vertices();
    const int nx = cells.x(), ny = cells.y(), nz = cells.z();
    require(X.rows() == (nx+1)*(ny+1)*(nz+1), "box vertex count");
    require(mesh.elements().size() == std::size_t(6*nx*ny*nz), "box tet count");
    require(mesh.boundary().size() == std::size_t(4*(nx*ny+ny*nz+nz*nx)), "boundary count");
    require(std::abs(mesh.volume() - size.prod()) < 1e-12, "mesh rest volume");
    require(std::abs(mesh.vertex_volumes().sum() - size.prod()) < 1e-12, "lumped volumes");
    const double expected_volume = size.prod() / mesh.elements().size();
    for (const auto& element : mesh.elements()) {
        require(std::abs(element.rest.volume - expected_volume) < 1e-13, "cell split volume");
        require(element.rest.deformation_gradient(element.gather(X)).isIdentity(1e-12),
                "non-identity reference gradient");
    }

    double area = 0;
    const Vector3d center = origin + 0.5 * size;
    for (const auto& [face, owner] : mesh.boundary()) {
        const Vector3d a = X.row(face[0]), b = X.row(face[1]), c = X.row(face[2]);
        const Vector3d normal = (b - a).cross(c - a);
        require(normal.dot(a - center) > 0, "inward boundary face");
        const auto& ids = mesh.elements().at(owner).vertices;
        for (int id : face) {
            require(std::find(ids.begin(), ids.end(), id) != ids.end(), "wrong face owner");
        }
        area += 0.5 * normal.norm();
    }
    const double expected_area = 2 * (size.x()*size.y() + size.y()*size.z() + size.z()*size.x());
    require(std::abs(area - expected_area) < 1e-12, "surface area");
}

TetPositions unit_tet() {
    TetPositions X;
    X << 0,0,0, 1,0,0, 0,1,0, 0,0,1;
    return X;
}

void check_invalid_mesh() {
    const auto X = unit_tet();
    expect_error([&] { TetMesh(X, {{0,1,2,4}}); }, "invalid index accepted");
    expect_error([&] { TetMesh(X, {{0,1,2,1}}); }, "repeated vertex accepted");
    expect_error([&] { TetMesh(X, {{0,1,2,3}, {1,2,0,3}}); }, "duplicate accepted");
    Positions points(6, 3);
    points << X, 0,0,-1, 0,0,2;
    expect_error([&] { TetMesh(points, {{0,1,2,3}}); }, "isolated vertex accepted");
    expect_error([&] { TetMesh(points, {{0,1,2,3}, {0,2,1,4}, {0,1,2,5}}); },
                 "third face owner accepted");
    expect_error([] { TetMesh::box({0,1,1}, {1,1,1}); }, "empty box accepted");
    expect_error<std::length_error>([] { TetMesh::box({65536,65536,1}, {1,1,1}); },
                                    "overflowing box accepted");
}

auto single_element() {
    return std::make_shared<const TetMesh>(unit_tet(), std::vector<pd::Tet>{{0,1,2,3}});
}

// Case 2. Exercise the production path including prediction, local projection,
// sparse assembly, three RHS columns, velocities and known-position elimination.
void check_one_global_step() {
    const pd::Parameters params{.time_step = 0.5, .density = 24, .stiffness = 24};
    pd::Solver solver(single_element(), params);
    require(solver.masses().isOnes(1e-12), "single tet masses");
    TetPositions Y, expected;
    Y << 0,0,0,  0,2,0, -1,0,0,  0,0,1;
    expected << 0,0.2,0,  0,1.6,0,  -1,0.1,0,  0,0.1,1;
    pd::StepInput input;
    input.iterations = 1;
    solver.reset({Y, TetPositions::Zero()});
    const auto report = solver.step(input);
    check_iterations(report);
    const auto& q = solver.state().positions;
    require(q.isApprox(expected, 1e-12), "free tet position");
    require(solver.state().velocities.isApprox((expected - Y) / params.time_step, 1e-12),
            "velocity update");
    require(q.colwise().mean().isApprox(Y.colwise().mean(), 1e-12), "centroid");
    require(std::abs(report.volume_ratio - 1.4) < 1e-12, "one-step volume ratio");
    const auto& it = report.iterations.at(0);
    require(std::abs(it.after_local - 2) < 1e-12 && std::abs(it.after_global - 0.8) < 1e-12,
            "fixed-target objective");
    solver.reset({Y + TetPositions::Ones(), TetPositions::Zero()});
    (void)solver.step(input);
    require(q.isApprox(expected + TetPositions::Ones(), 1e-12), "second RHS");

    solver.prepare(params, {0});
    solver.reset({Y, TetPositions::Zero()});
    (void)solver.step(input);
    expected << 0,0,0,  0,1.5,0,  -1,0,0,  0,0,1;
    require(q.isApprox(expected, 1e-12), "elimination with fixed origin");

    // u = R * (d,d,d). The rotated stretch stays symmetric positive definite,
    // so the local rotation stays R and every free vertex must move by u/2.
    const Eigen::RowVector3d u(-0.06, 0.06, 0.06);
    input.fixed_positions = u;
    solver.reset({Y, TetPositions::Zero()});
    (void)solver.step(input);
    expected.row(0) = u;
    expected.bottomRows<3>().rowwise() += 0.5 * u;
    require(q.isApprox(expected, 1e-12), "wrong sign of fixed/free coupling");
    require(solver.state().velocities.row(0).isApprox(u / params.time_step, 1e-12),
            "moving anchor velocity");
    require(solver.factorizations() == 2, "unnecessary factorization");
    std::cout << "PASS  One tet, E = " << it.after_local << " -> " << it.after_global
              << ", residual = " << it.relative_residual << ", fixed / moving anchors\n";
}

// Volumes 1/6 and 1/3. Both local targets are identity, so the assembled
// elastic part is a star centered at 0 with edge weights (3, 3, 1, 1/2).
void check_shared_face() {
    Positions X(5,3);
    X << unit_tet(), 0,0,-2;
    const auto mesh = std::make_shared<const TetMesh>(X, std::vector<pd::Tet>{{0,1,2,3}, {0,2,1,4}});
    pd::Solver solver(mesh, {.time_step = 1, .density = 24, .stiffness = 6});
    const Eigen::Vector<double, 5> masses(3,3,3,1,2);
    require(solver.masses().isApprox(masses, 1e-13) && mesh->boundary().size() == 6,
            "shared face masses or surface");
    Positions y = X;
    y(3,2) = 1.2;
    y(4,2) = -3.0;
    solver.reset({y, Positions::Zero(5,3)});
    pd::StepInput input;
    input.iterations = 1;
    const auto report = solver.step(input);
    check_iterations(report);
    constexpr double a = -1.0 / 23.0;
    Positions expected = X;
    expected.col(2) << a, a/2, a/2, 1.1 + a/2, -2.8 + a/5;
    require(solver.state().positions.isApprox(expected, 1e-12), "shared face assembly");
    require(std::abs(report.volume_ratios(0) - (1.1 - 0.5*a)) < 1e-12 &&
            std::abs(report.volume_ratios(1) - (1.4 + 0.4*a)) < 1e-12 &&
            std::abs(report.volume_ratio - (1.3 + 0.1*a)) < 1e-12,
            "volume weighting of unequal elements");
    std::cout << "PASS  Shared face, z0 = " << solver.state().positions(0,2)
              << ", weighted V/V0 = " << report.volume_ratio << '\n';
}

void check_state_and_diagnostics() {
    pd::Solver solver(single_element(), {}, {3, 1, 0, 2});
    pd::StepInput prescribed;
    prescribed.fixed_positions.resize(4,3);
    prescribed.fixed_positions << 0,0,-1, 1,0,0, 0,0,0, 0,1,0;
    const auto reflected = solver.step(prescribed);
    require(reflected.iterations.empty() && reflected.nonpositive == 1 &&
            reflected.min_j == -1 && reflected.volume_ratio == -1, "inversion detection");
    prescribed.fixed_positions.row(0).setZero();
    const auto flat = solver.step(prescribed);
    require(flat.nonpositive == 1 && flat.min_j == 0.0 && solver.factorizations() == 0,
            "all-fixed collapse detection");

    solver.prepare({}, {0});
    const auto before = solver.state();
    expect_error([&] { solver.prepare({}, {0,0}); }, "duplicate clamp accepted");
    expect_error([&] { solver.prepare({}, {4}); }, "nonexistent clamp accepted");
    expect_error([&] { solver.prepare({.time_step = 0}, {}); }, "zero step accepted");
    expect_error([&] { solver.prepare({.density = -1}, {}); }, "negative density accepted");
    expect_error([&] { solver.prepare({.stiffness = -1}, {}); }, "negative stiffness accepted");
    expect_error([&] { (void)solver.step(prescribed); }, "wrong target count accepted");
    expect_error([&] { solver.reset({Positions::Zero(4,3), Positions::Zero(3,3)}); },
                 "wrong velocity count accepted");
    pd::StepInput bad;
    bad.gravity.x() = std::numeric_limits<double>::quiet_NaN();
    expect_error([&] { (void)solver.step(bad); }, "NaN accepted");
    bad.gravity.x() = 0;
    bad.forces = Positions::Constant(4,3,1e200);
    expect_error<std::runtime_error>([&] { (void)solver.step(bad); }, "overflow accepted");
    require(solver.state().positions == before.positions && solver.state().velocities == before.velocities &&
            solver.state().step == before.step && solver.fixed_vertices() == std::vector<int>{0} &&
            solver.factorizations() == 1, "failure corrupted committed data");

    solver.reset({unit_tet(), TetPositions::Zero()});
    (void)solver.step();
    solver.prepare({}, {0});
    pd::Parameters p;
    p.stiffness *= 2;
    solver.prepare(p, {0});
    p.time_step *= 2;
    solver.prepare(p, {0});
    p.density *= 2;
    solver.prepare(p, {0});
    require(solver.factorizations() == 4 && solver.state().step == 1, "wrong factor lifetime");
}

}  // namespace

int main(int argc, char** argv) {
    try {
        if (argc != 1 && !(argc == 3 && std::string_view(argv[1]) == "--csv")) {
            throw std::invalid_argument("Usage: pd_tests [--csv path]");
        }
        check_reference_geometry();
        check_projection();
        std::cout << "PASS  Rest gradients, rigid motion, scale and proper rotations\n";
        check_box({1,2,3}, {2,3,4});
        check_box({4,4,4}, {1,1,1});
        check_box({8,8,8}, {1,1,1});
        check_invalid_mesh();
        std::cout << "PASS  Conforming mesh, volumes, outward faces and invalid inputs\n";
        check_one_global_step();
        check_shared_face();
        check_state_and_diagnostics();
        std::cout << "PASS  Inversions, state rollback and factor lifetime\n";
        checks::check_dynamics(argc == 3 ? argv[2] : nullptr);
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
