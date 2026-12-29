#include "pd/mesh_io.hpp"

#include <Eigen/LU>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace pd {
namespace {

namespace fs = std::filesystem;
constexpr int max_nodes = 5000;
constexpr int max_tets = 25000;
constexpr int max_records = 5 * max_tets;  // Also allow lower-dimensional labels.
constexpr std::uintmax_t max_bytes = 16 * 1024 * 1024;

void check(bool condition, const char* reason) {
    if (!condition) throw std::invalid_argument(reason);
}

// A bounded text reader. Counts and numeric tokens must be valid before they
// can control any allocations, indexing or iteration.
class Reader {
public:
    explicit Reader(const fs::path& file) {
        std::error_code error;
        const auto size = fs::file_size(file, error);
        check(!error, "Cannot open mesh file or its companion");
        check(size > 0 && size <= max_bytes, "Empty mesh or file exceeds 16 MiB");
        std::ifstream input(file, std::ios::binary);
        data_.resize(size);
        check(input.read(data_.data(), static_cast<std::streamsize>(size)).good() &&
              input.peek() == std::char_traits<char>::eof(), "Cannot read complete mesh");
        check(data_.find('\0') == std::string::npos, "Binary mesh is unsupported");
        if (data_.starts_with("\xef\xbb\xbf")) pos_ = 3;
    }

    std::string_view token() {
        skip();
        check(pos_ != std::string::npos, "Unexpected end of mesh file");
        const auto first = pos_;
        pos_ = data_.find_first_of(" \t\r\n#", first);
        return std::string_view(data_).substr(first, pos_ - first);
    }

    void expect(std::string_view name) {
        if (token() != name) throw std::invalid_argument("Expected " + std::string(name));
    }

    void finish() {
        skip();
        check(pos_ == std::string::npos, "Unexpected trailing mesh data");
    }

    void skip_name() {
        skip();
        check(pos_ != std::string::npos && data_[pos_] == '"', "Expected quoted physical name");
        pos_ = data_.find_first_of("\"\r\n", pos_ + 1);
        check(pos_ != std::string::npos && data_[pos_] == '"', "Unterminated physical name");
        ++pos_;
    }

    int integer() { return number<int>(); }

    int count(int min, int max, const char* message) {
        const int n = integer();
        check(n >= min && n <= max, message);
        return n;
    }

    double real() {
        const double value = number<double>();
        check(std::isfinite(value), "Mesh contains a non-finite value");
        return value;
    }

private:
    std::string data_;
    std::size_t pos_ = 0;

    void skip() {
        while (pos_ != std::string::npos) {
            pos_ = data_.find_first_not_of(" \t\r\n", pos_);
            if (pos_ == std::string::npos || data_[pos_] != '#') return;
            pos_ = data_.find_first_of("\r\n", pos_);
        }
    }

    template<class T>
    T number() {
        auto s = token();
        check(!s.starts_with("+-"), "Invalid numeric sign");
        if (s.front() == '+') s.remove_prefix(1);
        check(!s.empty() && s.size() <= 96, "Invalid numeric field");
        T value{};
        const auto end = s.data() + s.size();
        const auto result = std::from_chars(s.data(), end, value);
        check(result.ec == std::errc{} && result.ptr == end, "Invalid numeric field");
        return value;
    }
};

struct Data {
    Positions q;
    std::vector<Tet> tets;
    std::map<int,int> nodes;
    std::set<int> ids;

    explicit Data(Reader& f) : q(f.count(4, max_nodes, "Expected 4 to 5000 vertices"), 3) {}

    void node(Reader& f, int label) {
        const int i = static_cast<int>(nodes.size());
        check(label >= 0 && nodes.emplace(label, i).second, "Invalid or duplicate node ID");
        for (int k=0; k<3; ++k) q(i,k) = f.real();
    }

    void element_id(int id) {
        check(id >= 0 && ids.insert(id).second, "Invalid or duplicate element ID");
    }

    // Surface labels are redundant. Validate their indices, then let TetMesh
    // reconstruct oriented boundary faces and owner IDs from the volume.
    void cell(Reader& f, int corners) {
        Tet tet{};
        for (int k=0; k<corners; ++k) {
            const auto it = nodes.find(f.integer());
            check(it != nodes.end(), "Element refers to an unknown node");
            for (int j=0; j<k; ++j) check(tet[j] != it->second, "Repeated node in element");
            tet[k] = it->second;
        }
        if (corners == 4) {
            check(tets.size() < max_tets, "Mesh exceeds 25000 tetrahedra");
            tets.push_back(tet);
        }
    }
};

Data medit(const fs::path& path) {
    Reader f(path);
    f.expect("MeshVersionFormatted");
    f.count(1, 2, "Expected Medit ASCII version 1 or 2");
    f.expect("Dimension");
    f.expect("3");
    f.expect("Vertices");
    Data result(f);
    for (int i=0; i<result.q.rows(); ++i) {
        result.node(f, i+1);
        f.integer();  // Reference label.
    }
    while (true) {
        const auto section = f.token();
        if (section == "End") break;
        int corners = 0;
        if (section == "Edges") corners = 2;
        else if (section == "Triangles") corners = 3;
        else if (section == "Tetrahedra") corners = 4;
        else throw std::invalid_argument("Unsupported Medit section");
        const int count = f.count(0, corners == 4 ? max_tets : max_records, "Invalid Medit cell count");
        for (int i=0; i<count; ++i) {
            result.cell(f, corners);
            f.integer();
        }
    }
    f.finish();
    return result;
}

Data tetgen(const fs::path& path, bool from_nodes) {
    auto companion = path;
    companion.replace_extension(from_nodes ? ".ele" : ".node");
    Reader nodes(from_nodes ? path : companion);
    Data result(nodes);
    nodes.expect("3");
    const int attributes = nodes.count(0, 32, "Invalid node attribute count");
    const int marked = nodes.count(0, 1, "Invalid boundary marker flag");
    for (int i=0; i<result.q.rows(); ++i) {
        result.node(nodes, nodes.integer());
        for (int k=0; k<attributes; ++k) nodes.real();
        if (marked) nodes.integer();
    }
    nodes.finish();
    Reader elements(from_nodes ? companion : path);
    const int count = elements.count(1, max_tets, "Expected 1 to 25000 tetrahedra");
    elements.expect("4");
    const int tags = elements.count(0, 32, "Invalid element attribute count");
    for (int i=0; i<count; ++i) {
        result.element_id(elements.integer());
        result.cell(elements, 4);
        for (int k=0; k<tags; ++k) elements.real();
    }
    elements.finish();
    return result;
}

Data gmsh(const fs::path& path) {
    Reader f(path);
    f.expect("$MeshFormat");
    f.expect("2.2");
    f.expect("0");
    f.expect("8");
    f.expect("$EndMeshFormat");
    auto section = f.token();
    if (section == "$PhysicalNames") {
        const int count = f.count(0, max_records, "Invalid physical name count");
        for (int i=0; i<count; ++i) {
            f.count(0, 3, "Invalid physical dimension");
            f.integer();
            f.skip_name();
        }
        f.expect("$EndPhysicalNames");
        section = f.token();
    }
    check(section == "$Nodes", "Expected Gmsh nodes");
    Data result(f);
    for (int i=0; i<result.q.rows(); ++i) {
        const int id = f.integer();
        check(id > 0, "Expected positive Gmsh node ID");
        result.node(f, id);
    }
    f.expect("$EndNodes");
    f.expect("$Elements");
    const int count = f.count(1, max_records, "Invalid Gmsh element count");
    for (int i=0; i<count; ++i) {
        const int id = f.integer();
        check(id > 0, "Expected positive Gmsh element ID");
        result.element_id(id);
        const int type = f.integer();
        const int tags = f.count(0, 32, "Invalid Gmsh tag count");
        for (int k=0; k<tags; ++k) f.integer();
        switch (type) {
            case 15: result.cell(f, 1); break;
            case 1: result.cell(f, 2); break;
            case 2: result.cell(f, 3); break;
            case 4: result.cell(f, 4); break;
            default: throw std::invalid_argument("Unsupported Gmsh element type");
        }
    }
    f.expect("$EndElements");
    f.finish();
    return result;
}

// TetMesh already checks shared-face orientation and multiplicity. Here also
// reject solids held together only by a vertex or edge, and pinched boundaries.
void check_solid(const TetMesh& mesh) {
    const auto& cells = mesh.elements();
    const int n = static_cast<int>(mesh.vertices().rows());
    std::vector<Tet> adjacent(cells.size(), Tet{-1,-1,-1,-1});
    std::map<std::array<int,3>,std::pair<int,int>> faces;
    std::vector<int> seed(n), degree(n), boundary(n);
    std::vector<std::set<int>> neighbors(n);
    for (int i=0; i<static_cast<int>(cells.size()); ++i) {
        const auto& t = cells[i].vertices;
        for (int k=0; k<4; ++k) {
            const int v = t[k];
            seed[v] = i;
            ++degree[v];
            std::array<int,3> face{t[(k+1)%4],t[(k+2)%4],t[(k+3)%4]};
            neighbors[v].insert(face.begin(), face.end());
            std::sort(face.begin(), face.end());
            const auto [it, added] = faces.try_emplace(face, i, k);
            if (!added) {
                const auto [other, side] = it->second;
                adjacent[i][k] = other;
                adjacent[other][side] = i;
            }
        }
    }
    for (const auto& face : mesh.boundary()) for (int v : face.vertices) ++boundary[v];

    // Visit the full dual graph once, then the star of each vertex. A stamp
    // avoids repeatedly clearing an O(number of tetrahedra) visited array.
    std::vector<int> visited(cells.size(), -2), stack;
    const auto reachable = [&](int start, int vertex) {
        stack.assign(1, start);
        visited[start] = vertex;
        int count = 0;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            ++count;
            for (int k=0; k<4; ++k) {
                const int j = adjacent[i][k];
                if (j < 0 || visited[j] == vertex || cells[i].vertices[k] == vertex) continue;
                visited[j] = vertex;
                stack.push_back(j);
            }
        }
        return count;
    };
    check(reachable(0, -1) == static_cast<int>(cells.size()), "Disconnected tetrahedral mesh");
    for (int v=0; v<n; ++v) {
        // The link is a triangulated sphere (Euler 2) or disk (Euler 1).
        // Its faces are incident tetrahedra, its vertices the neighbors of v.
        const int twice_euler = 2*static_cast<int>(neighbors[v].size()) - degree[v] - boundary[v];
        check(reachable(seed[v], v) == degree[v] && twice_euler == (boundary[v] ? 2 : 4),
              "Non-manifold vertex or edge");
    }
}

TetMesh prepare(Data data) {
    auto& q = data.q;
    check(!data.tets.empty(), "Expected a volumetric tetrahedral mesh");
    const Eigen::RowVector3d lo = q.colwise().minCoeff(), hi = q.colwise().maxCoeff();
    const double height = hi.y() - lo.y();
    check(std::isfinite(height) && height > 0, "Invalid vertical extent");
    Eigen::RowVector3d origin = 0.5*lo + 0.5*hi;
    origin.y() = lo.y();
    std::set<std::array<double,3>> unique;
    for (int i=0; i<q.rows(); ++i) {
        q.row(i) = (q.row(i)-origin)/height;
        check(q.row(i).allFinite(), "Unrepresentable mesh coordinates");
        check(unique.insert({q(i,0),q(i,1),q(i,2)}).second, "Coincident mesh vertices");
    }
    for (auto& t : data.tets) {
        Eigen::Matrix3d edges;
        for (int i=0; i<3; ++i) edges.row(i) = q.row(t[i+1]) - q.row(t[0]);
        if (edges.determinant() < 0) std::swap(t[1], t[2]);
    }
    TetMesh result(std::move(q), data.tets);
    check_solid(result);
    return result;
}

}  // namespace

TetMesh load_tet_mesh(const fs::path& path) {
    auto ext = path.extension().u8string();
    for (auto& c : ext) if (c >= u8'A' && c <= u8'Z') c += u8'a'-u8'A';
    if (ext == u8".mesh") return prepare(medit(path));
    if (ext == u8".node" || ext == u8".ele") return prepare(tetgen(path, ext == u8".node"));
    if (ext == u8".msh") return prepare(gmsh(path));
    throw std::invalid_argument("Expected .mesh, .node/.ele or .msh");
}

}  // namespace pd
