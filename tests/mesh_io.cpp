#include "checks.hpp"
#include "pd/mesh_io.hpp"

#include <chrono>
#include <fstream>
#include <iostream>
#include <string>

namespace {

namespace fs = std::filesystem;
using checks::expect_error;
using checks::require;
using pd::load_tet_mesh;

// No assets or working-directory assumptions. Only remove files created here.
struct Fixtures {
    fs::path dir;
    Fixtures() {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = fs::path("build") / ("mesh-import-" + std::to_string(stamp));
        require(fs::create_directories(dir), "Cannot create mesh fixtures");
    }
    ~Fixtures() {
        std::error_code ignored;
        for (const auto& file : written) fs::remove(file, ignored);
        fs::remove(dir, ignored);
    }
    fs::path write(const fs::path& name, const std::string& data) {
        const auto target = dir / name;
        std::ofstream out(target, std::ios::binary);
        written.push_back(target);
        out << data;
        out.close();
        require(out.good(), "Cannot write mesh fixture");
        return target;
    }
    void reject(const fs::path& name, const std::string& data, const char* message) {
        const auto file = write(name, data);
        expect_error([&] { (void)load_tet_mesh(file); }, message);
    }
private:
    std::vector<fs::path> written;
};

// A triangular bipyramid with an uncentered bounding box, unequal sides and
// mixed input windings. Its original height is 2, so volume scales by 1/8.
const std::string header = "MeshVersionFormatted 2\nDimension 3\nVertices\n";
const std::string points = "5\n10 20 -6 0\n14 20 -6 0\n10 22 -6 0\n10 20 0 0\n10 20 -8 0\n";
const std::string cells = "Tetrahedra 2\n1 3 2 4 7\n1 3 2 5 9\nEnd";

void verify(const fs::path& file) {
    const auto mesh = load_tet_mesh(file);
    pd::Positions expected(5,3);
    expected << -1,0,-1, 1,0,-1, -1,1,-1, -1,0,2, -1,0,-2;
    require(mesh.vertices().rows()==5 && mesh.vertices().isApprox(expected, 1e-13),
            "Unexpected axis, translation or scale");
    require(mesh.elements().size()==2 && mesh.boundary().size()==6, "Wrong volume connectivity");
    require(std::abs(mesh.volume() - 4.0/3) < 1e-12, "Wrong normalized volume");
    for (const auto& e : mesh.elements()) {
        const auto F = e.rest.deformation_gradient(e.gather(mesh.vertices()));
        require(e.rest.volume > 0 && F.isApprox(Eigen::Matrix3d::Identity(), 1e-12),
                "Invalid oriented rest geometry");
    }
}

void medit(Fixtures& files) {
    verify(files.write(u8"双锥.MeSH", "\xef\xbb\xbf# orientation\r\n" + header + points +
        "Edges 1\n1 2 4\nTriangles 2\n1 3 4 1\n3 4 2 2\n" + cells + " # done"));
    verify(files.write("test.mesh", "MeshVersionFormatted\n1\nDimension\n3\nVertices\n"+points+cells));
    const auto fan = load_tet_mesh(files.write("interior.mesh", header+
        "5\n0 0 0 0\n1 0 0 0\n0 1 0 0\n0 0 1 0\n.25 2.5e-1 +0.25 0\n"
        "Tetrahedra 4\n1 2 3 5 0\n1 2 4 5 0\n1 3 4 5 0\n2 3 4 5 0\nEnd"));
    require(fan.boundary().size()==4 && std::abs(fan.volume()-1.0/6)<1e-12,
            "Invalid interior vertex star or spurious internal faces");
    auto reject = [&](const std::string& text, const char* message) {
        files.reject("bad.mesh", text, message);
    };
    const std::string prefix = header+points+"Tetrahedra ";
    reject("", "Accepted empty file");
    reject(header+"5001", "Accepted oversized vertex count");
    reject(header+"9999999999999999", "Accepted overflowing size");
    reject(header+"-1", "Accepted negative count");
    reject(prefix+"25001", "Accepted oversized tetrahedron count");
    const auto tail = points.substr(points.find("14"));
    reject(header+"5\n10 nan -6 0\n"+tail+cells, "Accepted non-finite coordinate");
    reject(header+"5\n14 20 -6 0\n"+tail+cells, "Accepted coincident vertices");
    reject(header+"5\n+-10 20 -6 0\n"+tail+cells, "Accepted malformed numeric sign");
    reject(header+points+"Triangles 1\n1 2 3 1\nEnd", "Accepted surface only");
    reject(prefix+"1\n1 2 3 4 0\nEnd", "Accepted isolated node");
    reject(prefix+"2\n1 2 3 4 0\n1 2 3 6 0\nEnd", "Accepted invalid index");
    reject(prefix+"2\n1 2 3 4 0\n1 2 5 5 0\nEnd", "Accepted repeated index");
    reject(prefix+"2\n1 2 3 4 0\n1 2 4 5 0\nEnd", "Accepted coplanar tetrahedron");
    reject(prefix+"3\n1 2 3 4 0\n1 2 3 5 0\n1 3 2 5 0\nEnd", "Accepted non-manifold face");
    reject(prefix+"2\n1 2 3 4 0\n1 2 3 5", "Accepted truncated input");
    reject(header+points+cells+" garbage", "Accepted trailing data");
    reject(header+"6\n0 0 0 0\n0 1 0 0\n1 0 0 0\n0 0 1 0\n-1 0 0 0\n0 0 -1 0\n"
           "Tetrahedra 2\n1 2 3 4 0\n1 2 5 6 0\nEnd", "Accepted edge-only connection");
    files.reject("surface.obj", header+points+cells, "Accepted unsupported extension");
}

void tetgen(Fixtures& files) {
    const std::string header = "5 3 1 1 # nodes, dimension, attribute, marker\n";
    const std::string rows = "50 10 20 -6 2.1 1\n0 14 20 -6 1 0\n9 10 22 -6 -1 0\n"
                             "3 10 20 0 2 1\n22 10 20 -8 3 1\n";
    const auto node = files.write("model.1.node", header+rows);
    expect_error([&] { (void)load_tet_mesh(node); }, "Accepted missing companion");
    const auto ele = files.write("model.1.ele", "2 4 1\n20 50 9 0 3 1\n0 50 9 0 22 1.5\n");
    verify(node);
    verify(ele);
    files.reject("model.1.node", header+"0"+rows.substr(2), "Accepted duplicate node ID");
    files.write("model.1.node", header+rows);
    files.reject("model.1.ele", "2 4 0\n0 50 9 0 3\n0 50 9 0 22", "Accepted duplicate element ID");
    files.reject("model.1.ele", "2 4 0\n0 50 9 0 3\n1 50 9 0 18", "Accepted unknown node");
    files.reject("model.1.ele", "2 10 0", "Accepted quadratic TetGen cells");
}

void gmsh(Fixtures& files) {
    const std::string preamble = "$MeshFormat\n2.2 0 8\n$EndMeshFormat\n";
    const std::string mesh = "$PhysicalNames\n1\n3 1 \"Elastic body\"\n$EndPhysicalNames\n"
        "$Nodes\n5\n50 10 20 -6\n77 14 20 -6\n9 10 22 -6\n3 10 20 0\n22 10 20 -8\n"
        "$EndNodes\n$Elements\n5\n1 15 0 50\n2 1 0 50 9\n3 2 1 1 50 9 3\n"
        "21 4 2 1 7 50 9 77 3\n11 4 0 50 9 77 22\n$EndElements\n";
    verify(files.write("model.msh", preamble+mesh));
    files.reject("bad.msh", "$MeshFormat\n4.1 0 8\n$EndMeshFormat\n"+mesh, "Accepted Gmsh 4");
    files.reject("bad.msh", "$MeshFormat\n2.2 1 8\n$EndMeshFormat\n"+mesh, "Accepted binary Gmsh");
    auto bad = mesh;
    bad.replace(bad.find("21 4"), 4, "21 11");
    files.reject("bad.msh", preamble+bad, "Accepted quadratic Gmsh elements");
}

}  // namespace

int main() {
    try {
        Fixtures files;
        medit(files);
        tetgen(files);
        gmsh(files);
        std::cout << "PASS  Medit, TetGen, Gmsh, orientation, normalization and invalid meshes\n";
    } catch (const std::exception& e) {
        std::cerr << "FAIL  " << e.what() << '\n';
        return 1;
    }
}
