#include "checks.hpp"
#include "pd/comparison.hpp"
#include "pd/models.hpp"

#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {
using checks::require;
using pd::Scene;

// No node lies at mid-height. A gauge cut through the surface must still
// recover the affine transverse strain, including the two different spans.
void section() {
    const pd::CompressionRig rig(std::make_shared<const pd::TetMesh>(
        pd::TetMesh::box({2,3,2},{1.6,1,0.7},{-0.8,0,-0.35})));
    auto q=rig.mesh()->vertices();
    const auto rest=rig.gauges(q);
    require(std::abs(rest.width-1)<1e-12 && std::abs(rest.height-1)<1e-12,"section rest");
    q.col(0)*=1.1;
    q.col(2)*=0.8;
    q.col(1)*=1.3;
    q.rowwise()+=Eigen::RowVector3d(1.2,0.5,-3.2);
    const auto moved=rig.gauges(q);
    require(std::abs(moved.width-0.95)<1e-12 && std::abs(moved.height-1.3)<1e-12 &&
            std::abs(moved.top_y-1.8)<1e-12,"affine gauge measurement");
}

void switch_model(const std::filesystem::path& dir) {
    pd::Comparison pair;
    const auto custom=pd::compression_samples()[3].material;
    pair.configure(0,custom);
    pd::Loading load;
    load.stretch=0.11;
    pair.set_loading(load);
    pair.reset(Scene::stretch);
    pair.advance(3);
    auto* old=&pair.mesh();
    checks::expect_error([&]{pair.replace_mesh(pd::load_model(dir/"missing.mesh"));},
                         "invalid model loaded");
    require(old==&pair.mesh() && pair.latest().step==1,"failed import changed comparison");
    pair.replace_mesh(pd::load_model(dir/"bellows.mesh"));
    require(pair.solver(0).parameters()==custom && pair.loading()==load && pair.scene()==Scene::stretch &&
            pair.history().size()==1 && !pair.grab(),"switch lost settings or retained history");
    for (int i=0;i<24;++i) pair.advance(5);
    require(std::abs(pair.latest().samples[0].height-1.11)<1e-10,"imported model clamp");
    const auto& boundary=pair.mesh().boundary();
    int face=0;
    for (;face<int(boundary.size());++face) {
        const auto& ids=boundary[face].vertices;
        if (std::all_of(ids.begin(),ids.end(),[&](int i){return pair.rig().top(i);})) break;
    }
    require(pair.pick(1,face,Eigen::Vector3d::Constant(1./3),true),"imported drag");
    pair.move({0.07,0,0});
    pair.advance(5);
    require(pair.scene()==Scene::free_drag && pair.grab(),"drag did not release clamp");
    pair.replace_mesh(pd::CompressionRig{});
    require(!pair.grab() && pair.latest().step==0 && pair.mesh().vertices().rows()==125,"reset topology");
}

struct Stats {
    double min_j=1, peak=0, penetration=0, v48=1, w48=1, v_end=1;
    int flips=0, fallbacks=0, corrections=0, corrected_steps=0;
    double min_raw=1;
};

bool trial(pd::Comparison& pair,const char* name,Scene scene,const char* label,std::ostream* csv) {
    pair.reset(scene);
    const bool collision=pair.collision_scene();
    Stats stats[2];
    const bool beam_drop=scene==Scene::drop && std::string_view(name)=="beam";
    const int steps=(csv || beam_drop) ? pd::CompressionRig::total_steps : (collision ? 26 : 5);
    for (int step=1;step<=steps;++step) {
        pair.advance(5);
        for (int i=0;i<2;++i) {
            const auto& s=pair.solver(i);
            const auto& q=s.state().positions;
            const auto& r=pair.latest().samples[i];
            auto& track=stats[i];
            require(q.allFinite() && s.state().step==static_cast<unsigned>(step) &&
                    std::isfinite(r.width+r.height+r.volume+r.force) &&
                    std::size_t(pair.volumes(i).size())==pair.mesh().elements().size(),"invalid imported state");
            if (scene!=Scene::drop) for (int id:pair.rig().fixed(108)) {
                require(q.row(id).isApprox(pair.mesh().vertices().row(id),1e-12),"base moved");
            }
            if (step==48) { track.v48=r.volume; track.w48=r.width; }
            if (collision) {
                const auto collider=pair.obstacle(step);
                for (int j=0;j<q.rows();++j)
                    require(collider.gap(q.row(j))>=-1.1e-10,"penetrating contact");
            }
            track.v_end=r.volume;
            track.min_j=std::min(track.min_j,r.min_j);
            track.min_raw=std::min(track.min_raw,r.raw_min_j);
            track.corrections+=r.corrections;
            track.corrected_steps+=r.corrections>0;
            track.flips+=r.inverted;
            track.fallbacks+=int(r.fallbacks);
            track.peak=std::max(track.peak,r.contact_force);
            track.penetration=std::max(track.penetration,r.penetration);
        }
    }
    if (beam_drop) require(stats[0].corrected_steps>0 && !stats[1].corrected_steps,
                           "beam impact guard was not selective");
    bool valid=true;
    for (int i=0;i<2;++i) {
        const auto& t=stats[i];
        valid &= t.min_j>=0.10-1e-8 && t.flips==0 && t.fallbacks==0 && (!collision || t.peak>0);
        if (csv) {
            *csv << name << ',' << label << ',' << char('A'+i) << ',' << steps << ','
                 << pair.mesh().vertices().rows() << ',' << pair.mesh().elements().size() << ','
                 << pair.mesh().boundary().size() << ',' << pair.mesh().volume() << ','
                 << t.min_j << ',' << t.flips << ',' << t.fallbacks << ',' << t.peak << ','
                 << t.penetration << ',' << t.v48 << ',' << t.w48 << ',' << t.v_end << ',' << t.min_raw << ','
                 << t.corrected_steps << ',' << t.corrections << '\n';
        }
    }
    std::cout<<(valid ? "PASS  " : "FAIL  ")<<name<<' '<<label<<"  min J "
             <<stats[0].min_j<<" / "<<stats[1].min_j<<"  peak "
             <<stats[0].peak<<" / "<<stats[1].peak<<std::endl;
    return valid;
}
}  // namespace

int main(int argc,char** argv) {
    try {
        const auto dir=pd::model_directory(argv[0]);
        std::ofstream data;
        if (argc==3 && std::string_view(argv[1])=="--csv") {
            data.exceptions(std::ios::failbit|std::ios::badbit);
            data.open(argv[2]);
            data<<std::setprecision(14)<<"model,scene,sample,steps,vertices,tets,faces,rest_volume,min_j,"
                    "inversions,fallbacks,peak_normal_load,max_depth,volume_48,width_48,volume_end,min_before_guard,corrected_steps,corrections\n";
        } else if (argc!=1) throw std::invalid_argument("Usage: pd_model_tests [--csv file]");
        section();
        switch_model(dir);
        bool valid=true;
        for (const char* name:{"bellows","arch","gear","beam"}) {
            const bool beam=std::string_view(name)=="beam";
            pd::Comparison pair(pd::load_model(dir/(std::string(name)+(beam ? ".obj" : ".mesh"))));
            if (beam) {
                require(pair.mesh().elements().size()==888 &&
                        std::abs(pair.mesh().volume()-148./343)<1e-12,"beam volume");
            }
            const auto rest=pair.rig().gauges(pair.mesh().vertices());
            require(std::abs(rest.width-1)<1e-10 && std::abs(rest.height-1)<1e-10,"rest ratio");
            constexpr const char* labels[]={"compression","stretch","shear","twist","drop","indentation"};
            for (int i=0;i<6;++i) {
                valid &= trial(pair,name,Scene(i),labels[i],data.is_open() ? &data : nullptr);
            }
        }
        if (data.is_open()) data.close();
        require(valid,"inversions, projection failure or missing contact");
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
