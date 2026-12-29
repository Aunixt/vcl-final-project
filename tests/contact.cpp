#include "checks.hpp"
#include "pd/comparison.hpp"

#include <Eigen/Geometry>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
using checks::require;
using checks::check_iterations;
using checks::expect_error;
using pd::Scene;
using Eigen::Vector3d;

auto fixture() {
    pd::TetPositions X;
    X << 0,0,0, 1,0,0, 0,1,0, 0,0,1;
    return std::make_shared<const pd::TetMesh>(X, std::vector<pd::Tet>{{0,1,2,3}});
}

void analytical() {
    // Unit nodal masses, zero stiffness. Two nodes approach an oblique plane.
    auto mesh=fixture();
    pd::Parameters p{.time_step=0.1,.density=24,.stiffness=0};
    pd::Solver solver(mesh,p);
    const Vector3d n(0.6,0.8,0);
    pd::StepInput step;
    step.collider.emplace();
    auto& wall=*step.collider;
    wall.normal=n;
    wall.restitution=0.5;
    wall.friction=0.2;
    const auto& X=mesh->vertices();
    pd::Positions q=X.rowwise() + (0.05*n).transpose();
    pd::Positions v=pd::Positions::Zero(4,3);
    v.rowwise() += (-n + 0.4*Vector3d::UnitZ()).transpose();
    solver.reset({q,v});
    const auto impact=solver.step(step);
    check_iterations(impact);
    const auto& c=impact.contact;
    require(c.points.size()==2 && std::abs(c.normal_force-10)<1e-10, "oblique reaction");
    require(std::abs(c.free_penetration-0.05)<1e-12 && c.penetration<1e-12,"oblique gap");
    const Vector3d after = solver.state().velocities.row(0);
    require(std::abs(n.dot(after)-0.5)<1e-12 && std::abs(after.z()-0.1)<1e-12,
            "normal restitution or Coulomb friction");
    require(solver.state().velocities.row(1).isApprox(v.row(1),1e-12),"spurious force outside contact");
    require(solver.step(step).contact.points.empty(),"separating contact stuck");

    wall = {};
    wall.shape=pd::Collider::Shape::sphere;
    wall.origin={0,-0.6,0};
    wall.velocity={0,2,0};
    wall.radius=0.5;
    solver.reset({X,pd::Positions::Zero(4,3)});
    const auto pushed=solver.step(step);
    check_iterations(pushed);
    require(pushed.contact.points.size()==1 && std::abs(solver.state().positions(0,1)-0.1)<1e-12 &&
            std::abs(solver.state().velocities(0,1)-2.0)<1e-12, "moving sphere boundary");
    wall.radius=0;
    expect_error([&]{(void)solver.step(step);},"invalid sphere accepted");
    wall={};
    wall.normal={0,2,0};
    expect_error([&]{(void)solver.step(step);},"nonunit normal accepted");
    wall={};
    wall.friction=-0.01;
    expect_error([&]{(void)solver.step(step);},"negative friction accepted");
    require(solver.state().step==1 && solver.factorizations()==1,"contact rebuilt factor or broke rollback");

    wall={};
    solver.reset({X,pd::Positions::Zero(4,3)});
    const auto& tri=mesh->boundary()[0].vertices;
    Vector3d w=Vector3d::Zero();
    for (int j=0;j<3;++j) if (tri[j]==0) w[j]=1;
    step.drag=pd::SurfaceDrag{0,w,{0,-0.2,0},40};
    const auto dragged=solver.step(step);
    check_iterations(dragged);
    require(std::abs(dragged.contact.normal_force-8)<1e-10 &&
            std::abs(solver.state().positions(0,1))<1e-10,"drag and contact coupling");
    solver.prepare(p,{0});
    step.drag.reset();
    step.fixed_positions=pd::Positions::Zero(1,3);
    step.fixed_positions(0,1)=-0.2;
    expect_error([&]{(void)solver.step(step);},"impossible clamp accepted");
    std::cout << "PASS  Oblique impact, rebound, friction, separation, sphere, drag and rollback\n";
}

void orientation() {
    const auto mesh=fixture();
    pd::Parameters p{.time_step=0.1,.density=24,.stiffness=0};
    pd::Solver body(mesh,p,{0,1,3});
    pd::Positions v=pd::Positions::Zero(4,3);
    v(2,1)=-10.2;
    const auto& X=mesh->vertices();
    body.reset({X,v});
    pd::StepInput input;
    input.guard_orientation=true;
    const auto clamped=body.step(input);
    require(clamped.corrections==1 && std::abs(clamped.raw_min_j+0.02)<1e-12 &&
            std::abs(clamped.min_j-0.10)<1e-12 && !clamped.nonpositive,"single-cell orientation correction");
    for (int id:{0,1,3}) require(body.state().positions.row(id)==X.row(id),"correction moved clamp");

    body.prepare(p,{});
    v.col(1).setConstant(-0.5);
    v(2,1)=-9.8;
    body.reset({X,v});
    input.collider.emplace();
    const auto contact=body.step(input);
    require(contact.corrections && contact.min_j>=0.10-1e-8 && contact.contact.points.size()==3 &&
            contact.contact.penetration<1e-10,"correction broke contact");
    for (int id:{0,1,3}) require(std::abs(body.state().positions(id,1))<1e-10,"active contact lifted");

    body.prepare(p,{0,1,2,3});
    body.reset({X,v});
    input.collider.reset();
    input.fixed_positions=X;
    input.fixed_positions(2,1)=-0.1;
    expect_error<std::runtime_error>([&]{(void)body.step(input);},"impossible orientation was accepted");
    require(body.state().step==0 && body.state().positions==X,"failed correction committed state");
    input.guard_orientation=false;
    require(body.step(input).nonpositive==1,"unguarded diagnostic suppressed inversion");
    std::cout<<"PASS  Orientation projection, active contact, fixed nodes and rollback\n";
}

void resting() {
    auto mesh=fixture();
    pd::Solver object(mesh,{.density=24,.stiffness=0});
    pd::StepInput input;
    input.gravity={0,-9.81,0};
    input.collider.emplace();
    input.collider->restitution=0.5;
    // Remove the fourth free particle by prescribing its height.
    object.prepare(object.parameters(),{2});
    for (int i=0;i<50;++i) {
        const auto r=object.step(input);
        check_iterations(r);
        require(std::abs(r.contact.normal_force-3*9.81)<1e-9 &&
                r.contact.penetration<1e-12 && object.state().velocities.norm()<1e-10,
                "resting support or micro-bounce");
    }
    std::cout << "PASS  Static support equals weight for 50 steps\n";
}

// Independent virtual-work check. Perturb only the top boundary, holding all
// other committed positions fixed. Angle increments are measured in radians.
void check_load(const pd::Solver& solver,const pd::Reading& reading,Scene scene) {
    const auto& mesh=solver.mesh();
    const auto& material=solver.parameters();
    const auto energy=[&](double d) {
        auto q=solver.state().positions;
        for (int i=0;i<q.rows();++i) if (mesh.vertices()(i,1)==1) {
            if (scene==Scene::twist) {
                const Vector3d p=q.row(i);
                q.row(i)=(Eigen::AngleAxisd(d,Vector3d::UnitY())*p).transpose();
            } else q(i,scene==Scene::shear ? 0 : 1)+=d;
        }
        double total=0;
        for (const auto& e:mesh.elements()) {
            const auto F=e.rest.deformation_gradient(e.gather(q));
            total+=e.rest.volume*pd::project_material(F,material).energy_density(F,material);
        }
        return total;
    };
    const double load=scene==Scene::twist ? reading.torque :
                      scene==Scene::shear ? reading.shear : reading.force;
    constexpr double delta=1e-6;
    const double derivative=(energy(delta)-energy(-delta))/(2*delta);
    require(load<0 && std::abs(derivative+load)<1e-6,"top force or torque disagrees with energy");
}

void settings() {
    pd::Comparison pair;
    pd::Loading p;
    p.stretch=0.36;
    expect_error([&]{pair.set_loading(p);},"out-of-range settings");
    require(pair.loading()==pd::Loading{},"invalid settings changed active scene");
    p={};
    p.compression=0.12;
    pair.set_loading(p);
    for (int i=0;i<24;++i) pair.advance(5);
    for (const auto& r:pair.latest().samples) {
        require(std::abs(r.height-0.88)<1e-12,"custom clamp displacement");
    }
    p.drop_height=0;
    p.horizontal_speed=-0.3;
    pair.set_loading(p);
    pair.reset(Scene::drop);
    require(pair.solver(0).fixed_vertices().empty() && pair.latest().step==0 &&
            std::abs(pair.solver(1).state().velocities(0,0)+0.3)<1e-12,"drop initialization");
    require(pair.pick(0,0,Vector3d::Constant(1.0/3),true),"surface drag in collision scene");
    pair.move({0,-0.1,0});
    pair.advance(5);
    for (const auto& r:pair.latest().samples) {
        require(r.contacts>0 && r.penetration<1.1e-10,"grab disabled unilateral contact");
    }
    pair.reset(Scene::indentation);
    require(!pair.grab() && pair.contact(0).points.empty(),"reset retained stale contacts");
    std::cout << "PASS  Load controls, collision dragging and scene reset\n";
}

void trial(Scene scene,const char* name,std::ostream* file) {
    pd::Comparison pair;
    pair.reset(scene);
    double min_j=1, max_depth=0, max_free=0, peak=0;
    int contacts=0, first=0, last=0;
    const bool collision=pair.collision_scene();
    std::array<std::size_t,2> factors{pair.solver(0).factorizations(),pair.solver(1).factorizations()};
    for (int n=1;n<=pd::CompressionRig::total_steps;++n) {
        pair.advance(5);
        for (int i=0;i<2;++i) {
            const auto& s=pair.solver(i);
            const auto& q=s.state().positions;
            const auto& r=pair.latest().samples[i];
            const auto& c=pair.contact(i);
            require(s.state().step==std::uint64_t(n) && q.allFinite(),"asynchronous scene");
            require(r.inverted==0 && r.fallbacks==0,"inverted element or failed projection");
            min_j=std::min(min_j,r.min_j);
            peak=std::max(peak,c.normal_force);
            max_depth=std::max(max_depth,c.penetration);
            max_free=std::max(max_free,c.free_penetration);
            if (!c.points.empty()) {
                if (!first) first=n;
                last=n;
                contacts=std::max(contacts,int(c.points.size()));
            }
            if (collision) {
                const auto obstacle=pair.obstacle(n);
                for (int j=0;j<q.rows();++j) {
                    require(obstacle.gap(q.row(j))>=-1.1e-10,"geometric penetration");
                }
                require(c.gap_error<=1e-10 && s.factorizations()==factors[i],"contact convergence or factor reuse");
                for (const auto& point:c.points) {
                    require(point.reaction>0 && point.normal.allFinite(),"non-compressive contact");
                }
            } else if (n==48) {
                if (i==0) check_load(s,r,scene);
                const int id=int(q.rows())-1;
                Vector3d target=pair.mesh().vertices().row(id);
                if (scene==Scene::twist) target=Eigen::AngleAxisd(
                    40*std::acos(-1.0)/180,Vector3d::UnitY())*target;
                if (scene==Scene::stretch) target.y()+=0.22;
                if (scene==Scene::shear) target.x()+=0.35;
                require(q.row(id).transpose().isApprox(target,1e-12),"incorrect prescribed top face");
            }
            if (file) {
                *file<<name<<','<<char('A'+i)<<','<<n<<','<<r.volume<<','<<r.height<<','<<r.width
                     <<','<<r.min_j<<','<<r.inverted<<','<<r.fallbacks<<','<<r.contacts
                     <<','<<r.contact_force<<','<<c.free_penetration<<','<<c.penetration
                     <<','<<c.gap_error<<','<<c.sweeps<<','<<r.force<<','<<r.shear<<','<<r.torque<<'\n';
            }
        }
    }
    require(pair.finished(),"incorrect end of scene");
    if (collision) require(first>1 && max_free>1e-5 && contacts>0 && peak>0,"no impact");
    else require(contacts==0,"spurious contact");
    if (scene==Scene::indentation) require(last<80,"indenter stuck");
    std::cout << "PASS  " << name << "  min J " << min_j << "  contact steps " << first << " to "
              << last << "  peak nodes " << contacts << "  peak reaction " << peak
              << "  depth " << max_free << " -> " << max_depth << std::endl;
}

}  // namespace

int main(int argc,char** argv) {
    try {
        std::ofstream data;
        if (argc==3 && std::string_view(argv[1])=="--csv") {
            data.exceptions(std::ios::failbit|std::ios::badbit);
            data.open(argv[2]);
            data << std::setprecision(14) << "scene,sample,step,volume_ratio,top_y,mid_width,min_j,"
                    "inverted,fallbacks,points,normal_load,unconstrained_depth,depth,gap_error,sweeps,top_fy,top_fx,top_my\n";
        } else if (argc!=1) throw std::invalid_argument("Usage: pd_contact_tests [--csv file]");
        analytical();
        resting();
        orientation();
        settings();
        auto* file=data.is_open() ? &data : nullptr;
        trial(Scene::stretch,"stretch",file);
        trial(Scene::shear,"shear",file);
        trial(Scene::twist,"twist",file);
        trial(Scene::drop,"drop",file);
        trial(Scene::indentation,"indentation",file);
        if (file) data.close();
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
