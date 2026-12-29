#include "pd/comparison.hpp"
#include "pd/models.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string_view>

namespace {

// Probe impact sensitivity on the same specimen. Sample every substep so a
// short inversion cannot be hidden by the 60 Hz display cadence.
void measure(std::ostream& out,const std::filesystem::path& file,int grid,int subdivisions,
             double height,int material,int iterations=5,bool guard=false) {
    pd::Comparison pair(pd::load_model(file,grid));
    auto load=pair.loading();
    load.drop_height=height;
    pair.set_loading(load);
    pair.reset(pd::Scene::drop);
    const auto sample=pd::compression_samples()[material];
    auto params=sample.material;
    params.time_step/=subdivisions;
    pd::Solver solver(pair.rig().mesh(),params);
    solver.reset(pair.solver(0).state());
    pd::StepInput input;
    input.collider=pair.obstacle(0);
    input.gravity.y()=-9.81;
    input.iterations=iterations;
    input.guard_orientation=guard;
    double worst=1,penetration=0;
    int at=0,flips=0,steps=0,corrected=0;
    for (int k=1;k<=pd::CompressionRig::total_steps*subdivisions;++k) {
        const auto r=solver.step(input);
        if (r.min_j<worst) { worst=r.min_j; at=k; }
        if (r.nonpositive) ++steps;
        flips+=r.nonpositive;
        corrected+=r.corrections>0;
        penetration=std::max(penetration,r.contact.penetration);
    }
    out<<sample.name<<','<<grid<<','<<solver.mesh().elements().size()<<','<<height<<','
       <<subdivisions<<','<<iterations<<','<<worst<<','<<at*params.time_step<<','
       <<steps<<','<<flips<<','<<penetration<<','<<guard<<','<<corrected<<std::endl;
}
}

int main(int argc,char** argv) {
    try {
        if (argc!=2) throw std::invalid_argument("Usage: pd_impact output.csv");
        std::ofstream out;
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out.open(argv[1]);
        out<<std::setprecision(14)<<"material,grid,tets,height,substeps,iterations,min_j,"
                                    "worst_time,steps_with_inversions,inversions,max_depth,guard,corrected_steps\n";
        const auto file=pd::model_directory(argv[0])/"beam.obj";
        for (int r:{5,7,9}) measure(out,file,r,1,0.36,0);
        for (int n:{2,4}) measure(out,file,7,n,0.36,0);
        for (double h:{0.12,0.18,0.24,0.30}) measure(out,file,7,1,h,0);
        for (int m:{1,2,3}) measure(out,file,7,1,0.36,m);
        for (int k:{10,20}) measure(out,file,7,1,0.36,0,k);
        for (int r:{5,7,9}) measure(out,file,r,1,0.36,0,5,true);
        out.close();
    } catch (const std::exception& e) {
        std::cerr<<"FAIL  "<<e.what()<<'\n';
        return 1;
    }
}
