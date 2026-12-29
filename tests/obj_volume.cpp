#include "checks.hpp"
#include "pd/obj_volume.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

namespace {
using checks::require;
using checks::expect_error;
namespace fs=std::filesystem;

struct Fixture {
    fs::path directory=fs::current_path()/("pd-obj-"+std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::path path=directory/"test mesh.obj";

    Fixture() {
        if (!fs::create_directory(directory)) throw std::runtime_error("cannot create OBJ test directory");
    }
    ~Fixture() {
        std::error_code ec;
        fs::remove(path,ec);
        fs::remove(directory,ec);
    }
    pd::TetMesh load(const std::string& data,int resolution=7) const {
        std::ofstream out;
        out.exceptions(std::ios::failbit|std::ios::badbit);
        out.open(path,std::ios::binary);
        out<<data;
        out.close();
        return pd::voxelize_obj(path,resolution);
    }
};

const std::string cube=R"(# Translated, scaled cube with one unused vertex
v 100 100 100
v -2 11 20
v  2 11 20
v  2 15 20
v -2 15 20
v -2 11 24
v  2 11 24
v  2 15 24
v -2 15 24
vt 0 0
vn 0 0 1
f -8/1/1 -7//1 -6/1 -5 # mixed corner references
f 6 7 8 9
f 2 3 7 6
f 3 4 8 7
f 4 5 9 8
f 5 2 6 9
)";

const std::string tetra=R"(v 0 0 0
v 1 0 0
v 0 1 0
v 0 0 1
f -4 -3 -2
f -4 -2 -1
f -4 -3 -1
f -3 -2 -1
)";

// Extruded 3 x 3 square with a 1 x 1 through hole along Z.
std::string tunnel() {
    std::string s;
    for (int z=0;z<=1;++z) {
        for (const auto* xy:{"0 0","3 0","3 3","0 3","1 1","2 1","2 2","1 2"}) {
            s+="v "+std::string(xy)+" "+std::to_string(z)+"\n";
        }
    }
    const auto quad=[&](int a,int b,int c,int d) {
        s+="f";
        for (int id:{a,b,c,d}) s+=" "+std::to_string(id);
        s+="\n";
    };
    for (int i=0;i<4;++i) {
        const int a=i+1,b=(i+1)%4+1;
        quad(a,b,b+4,a+4);
        quad(a+8,b+8,b+12,a+12);
        quad(a,b,b+8,a+8);
        quad(a+4,b+4,b+12,a+12);
    }
    return s;
}

void verify(const Fixture& file) {
    // Rays on triangulation diagonals must count each square exactly once.
    const auto box=file.load("\xEF\xBB\xBF"+cube);
    const auto& q=box.vertices();
    require(q.rows()==512 && box.elements().size()==2058 && box.boundary().size()==588,
            "cube topology");
    require(std::abs(box.volume()-1)<1e-12 && box.vertex_volumes().minCoeff()>0,
            "cube volume or orphaned vertices");
    require(q.col(1).minCoeff()==0 && q.col(1).maxCoeff()==1 &&
            std::abs(q.col(0).mean())<1e-12 && std::abs(q.col(2).mean())<1e-12,
            "output normalization");
    for (const auto& e:box.elements()) {
        require(e.rest.volume>0 && e.rest.deformation_gradient(e.gather(q)).isIdentity(1e-12),
                "element orientation or rest gradient");
    }

    // x+y+z <= 1 accepts i+j+k <= 4 on a 6^3 grid. Recenter the five occupied layers.
    const auto stepped=file.load(tetra,6);
    require(stepped.elements().size()==35*6 && std::abs(stepped.volume()-35.0/125)<1e-12,
            "oblique surface or occupied bounds");
    const auto arch=file.load(tunnel(),3);
    require(arch.vertices().rows()==32 && arch.elements().size()==48 && arch.boundary().size()==64,
            "tunnel topology");
    require(std::abs(arch.volume()-8.0/27)<1e-12,"filled hole in voxelization");
}

void rejected(const Fixture& file) {
    expect_error([&]{ (void)pd::voxelize_obj(file.path); },"missing file");
    expect_error([&]{ file.load(cube,1); },"low resolution");
    expect_error([&]{ file.load(cube,16); },"high resolution");
    const auto open=cube.substr(0,cube.rfind("f "));
    for (const auto& data:{std::string{},open,cube+"f 5 2 6 9\n",cube+"f 1 2 2\n",
            cube+"f 1 2 10\n",cube+"f 0 2 3\n",cube+"f 2// 3 4\n",cube+"f -10 1 2\n",
            cube+"v nan 0 0\n",tetra+tetra,std::string(65537,'#')+"\n"+cube}) {
        expect_error([&]{ file.load(data); },"invalid OBJ accepted");
    }
    // Closed connectivity alone cannot exclude flat bounds or a collinear face.
    auto flat=tetra;
    flat.replace(flat.find("v 0 0 1"),7,"v 0.5 0.5 0");
    expect_error([&]{ file.load(flat); },"flat surface");
    auto collapsed=tetra;
    collapsed.replace(collapsed.find("v 0 0 1"),7,"v 1 0 1");
    collapsed.replace(collapsed.find("v 1 0 0"),7,"v 0 0.5 0");
    expect_error([&]{ file.load(collapsed); },"degenerate triangle");
}
}  // namespace

int main() {
    try {
        Fixture file;
        rejected(file);
        verify(file);
        std::cout<<"PASS  Closed OBJ voxelization, topology, unit height, ray ties and input errors\n";
    } catch (const std::exception& e) {
        std::cerr<<"FAIL  "<<e.what()<<'\n';
        return 1;
    }
}
