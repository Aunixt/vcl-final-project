#include "checks.hpp"
#include "pd/comparison.hpp"
#include "camera.hpp"

#include <iostream>

namespace {

using checks::require;
using checks::expect_error;
using viewer::V3;

void spring() {
    pd::TetPositions X;
    X << 0,0,0, 1,0,0, 0,1,0, 0,0,1;
    const auto mesh = std::make_shared<const pd::TetMesh>(X, std::vector<pd::Tet>{{0,1,2,3}});
    pd::Solver solver(mesh, {.time_step=1, .density=24, .stiffness=0}, {0});
    const auto& ids = mesh->boundary()[0].vertices;
    const V3 w(0.2, 0.3, 0.5), offset(0.1, 0.2, -0.04);
    V3 target = offset;
    double sum = 0;
    for (int i = 0; i < 3; ++i) {
        target += w[i] * X.row(ids[i]).transpose();
        if (ids[i] != 0) sum += w[i]*w[i];
    }
    pd::StepInput step;
    step.drag = pd::SurfaceDrag{0, w, target, 4};
    const auto r = solver.step(step);
    checks::check_iterations(r);
    pd::TetPositions expected = X;
    for (int i = 0; i < 3; ++i) {
        if (ids[i] != 0) expected.row(ids[i]) += 4*w[i]/(1+4*sum) * offset.transpose();
    }
    require(solver.state().positions.isApprox(expected, 1e-12), "rank-one drag update");
    require(std::abs(r.iterations.front().after_local - 2*offset.squaredNorm()) < 1e-12,
            "missing spring energy");
    step.drag->weights[0] = -1;
    expect_error([&]{ (void)solver.step(step); }, "invalid barycentric weight");
    step.drag.reset();
    (void)solver.step(step);
    require(solver.factorizations() == 1, "point spring caused refactor");
}

void picking() {
    pd::Comparison pair;
    viewer::Camera cam;
    const viewer::Rect viewport{170,120,540,405};
    const V3 point(0.11,0.42,0.5);
    for (int k = 0; k < 2; ++k) {
        viewer::View view(cam, viewport);
        const auto px = view.project(point);
        const auto hit = view.pick(pair.mesh(), pair.solver(0).state().positions, px);
        require(hit && pair.point(0, hit->face, hit->weights).isApprox(point, 1e-11),
                "surface hit did not match front point");
        const auto delta = viewer::V2(15,-13);
        require((view.project(point + view.displacement(delta)) - px).isApprox(delta, 1e-11),
                "screen delta mismatch");
        require(!view.pick(pair.mesh(), pair.solver(0).state().positions, {171,121}), "picked background");
        const Eigen::Vector4f clip = view.matrix * point.cast<float>().homogeneous();
        require(std::abs(px.x() - (viewport.x + (clip.x()+1)*viewport.w/2)) < 1e-4 &&
                std::abs(px.y() - (viewport.y + (1-clip.y())*viewport.h/2)) < 1e-4,
                "GL and CPU disagree");
        cam.rotate({50,20});
        cam.scroll(2);
    }
}

void compare() {
    pd::Comparison pair;
    for (int n = 0; n < 48; ++n) pair.advance(5);
    require(pair.latest().samples[1].volume > pair.latest().samples[0].volume + 0.1,
            "material comparison");
    require(pair.solver(1).state().step == pair.latest().step, "time mismatch");
    pair.reset(pd::Scene::free_drag);
    const auto& mesh = pair.mesh();
    int top = -1;
    for (const auto& f : mesh.boundary()) {
        ++top;
        if (std::all_of(f.vertices.begin(), f.vertices.end(),
            [&](int i){return mesh.vertices()(i,1)==1;})) break;
    }
    const auto w = V3::Constant(1.0/3);
    require(pair.pick(0, top, w, false), "top grab");
    const auto initial = pair.point(0, top, w);
    pair.move({0.16,0,0});
    for (int n = 0; n < 4; ++n) pair.advance(3);
    require(pair.point(0, top, w).x() > initial.x() + 0.04 &&
            pair.point(1, top, w).isApprox(initial,1e-10), "single sample drag");
    pair.release();
    require(pair.pick(1, top, w, true), "linked grab");
    pair.move({0.0,0.22,0});
    for (int n = 0; n < 5; ++n) pair.advance(3);
    require(pair.point(0, top, w).y() > 1.05 && pair.point(1, top, w).y() > 1.05,
            "linked drag");
    pair.release();
    const auto step = pair.latest().step;
    expect_error([&]{ pair.advance(0); }, "invalid iterations");
    require(pair.solver(0).state().step == step && pair.solver(1).state().step == step,
            "failed pair advance mutated state");
    pair.configure(1, pd::compression_samples()[3].material);
    require(pair.history().size() == 1 && pair.latest().step == 0 && !pair.grab(), "reset history");
}

}  // namespace

int main() {
    try {
        spring();
        picking();
        compare();
        std::cout << "PASS  Spring, camera, picking, comparison, linked and independent grabs\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
