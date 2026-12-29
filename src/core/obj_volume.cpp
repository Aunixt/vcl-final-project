#include "pd/obj_volume.hpp"

#include <Eigen/Geometry>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace pd {
namespace {

using V3 = Eigen::Vector3d;
using Face = std::vector<int>;
struct Surface {
    std::vector<V3> points;
    std::vector<Face> faces;
};

[[noreturn]] void fail(const char* reason) {
    throw std::invalid_argument(std::string("OBJ: ") + reason);
}

int index(std::string_view field) {
    int n = 0;
    const auto end = field.data()+field.size();
    const auto result = std::from_chars(field.data(),end,n);
    if (result.ec!=std::errc{} || result.ptr!=end || n==0) fail("bad face index");
    return n;
}

int vertex(std::string_view token, int count) {
    const auto sep = token.find('/');
    const int raw = index(token.substr(0,sep));
    if (raw>count || raw < -count) fail("vertex index out of range");
    // Accept v, v/vt, v//vn and v/vt/vn. Attribute data is never dereferenced.
    if (sep!=token.npos) {
        token.remove_prefix(sep+1);
        const auto second = token.find('/');
        if (second!=0) index(token.substr(0,second));
        if (second!=token.npos) index(token.substr(second+1));
    }
    return raw<0 ? count+raw : raw-1;
}

Surface parse(const std::filesystem::path& path) {
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if (!in) fail("cannot open file");
    const auto bytes=in.tellg();
    if (bytes<0 || bytes>16*1024*1024) fail("invalid file size or larger than 16 MiB");
    in.seekg(0);
    Surface s;
    std::string line, kind, token;
    int corners=0;
    while (std::getline(in,line)) {
        if (line.size()>65536) fail("line too long");
        if (line.starts_with("\xEF\xBB\xBF")) line.erase(0,3);
        std::istringstream row(line.substr(0,line.find('#')));
        if (!(row>>kind)) continue;
        if (kind=="v") {
            if (s.points.size()>=100000) fail("too many vertices");
            V3 p;
            if (!(row>>p.x()>>p.y()>>p.z()) || !p.allFinite()) fail("invalid vertex");
            // Optional homogeneous coordinate and per-vertex colors are unused.
            double extra;
            while (row>>std::ws && !row.eof()) {
                if (!(row>>extra) || !std::isfinite(extra)) fail("invalid vertex attribute");
            }
            s.points.push_back(p);
        } else if (kind=="f") {
            Face face;
            while (row>>token) {
                if (++corners>600000) fail("too many face corners");
                face.push_back(vertex(token,int(s.points.size())));
            }
            if (face.size()<3) fail("face needs at least three vertices");
            s.faces.push_back(std::move(face));
        }
    }
    if (!in.eof() || s.faces.empty()) fail("unreadable or missing surface");
    return s;
}

struct Sets {
    std::vector<int> parent;
    explicit Sets(int count) : parent(count,-1) {}
    int root(int i) {
        if (parent[i]<0) return i;
        return parent[i]=root(parent[i]);
    }
    void join(int a,int b) {
        a=root(a);
        b=root(b);
        if (a==b) return;
        if (parent[a]>parent[b]) std::swap(a,b);
        parent[a]+=parent[b];
        parent[b]=a;
    }
};

// Each undirected edge must have two incident faces. Joining the corresponding
// corners at both ends also detects pinched vertices with disjoint face fans.
void check_shell(const std::vector<Face>& faces,int vertices) {
    struct Edge { int face, left, right; };
    int count=0;
    for (const auto& f:faces) count+=int(f.size());
    Sets shells(int(faces.size())), fans(count);
    std::vector<int> last(vertices,-1);
    std::map<std::pair<int,int>,Edge> edges;
    int base=0;
    for (int i=0;i<int(faces.size());++i) {
        const auto& f=faces[i];
        for (int j=0;j<int(f.size());++j) {
            const int k=(j+1)%int(f.size());
            int a=f[j], b=f[k], u=base+j, v=base+k;
            if (last[a]==i) fail("repeated face vertex");
            last[a]=i;
            if (a>b) { std::swap(a,b); std::swap(u,v); }
            auto [it,inserted]=edges.try_emplace(std::pair{a,b},Edge{i,u,v});
            if (inserted) continue;
            auto& e=it->second;
            if (e.face<0) fail("non-manifold edge");
            shells.join(i,e.face);
            fans.join(u,e.left);
            fans.join(v,e.right);
            e.face=-1;
        }
        base+=int(f.size());
    }
    for (const auto& item:edges) if (item.second.face>=0) fail("open surface");
    std::fill(last.begin(),last.end(),-1);
    int corner=0;
    for (int i=0;i<int(faces.size());++i) {
        if (shells.root(i)!=shells.root(0)) fail("disconnected shells");
        for (int id:faces[i]) {
            const int fan=fans.root(corner++);
            if (last[id]>=0 && last[id]!=fan) fail("non-manifold vertex");
            last[id]=fan;
        }
    }
}

// Rays travel along X. Each row stores a parity bit for each cell center,
// plus bit zero for a point before the first cell (always outside).
struct Grid {
    int nx,ny,nz;
    V3 spacing;
    std::vector<unsigned> rows;

    // Evaluate a shared edge in a canonical direction so reversed endpoints
    // give exactly opposite signs. Include the boundary in only one direction.
    static double edge(const V3& a,const V3& b,double y,double z) {
        const auto side=[&](const V3& u,const V3& v) {
            return (v.y()-u.y())*(z-u.z())-(v.z()-u.z())*(y-u.y());
        };
        if (a.z()<b.z() || (a.z()==b.z() && a.y()<b.y())) return side(a,b);
        const double value=side(b,a);
        return value==0 ? -1 : -value;
    }

    void rasterize(const V3& a,V3 b,V3 c) {
        const V3 normal=(b-a).cross(c-a);
        if (normal.squaredNorm()<=1e-28) fail("degenerate triangle");
        if (normal.x()==0) return;
        if (normal.x()<0) std::swap(b,c);
        const int y0=std::max(0,int(std::min({a.y(),b.y(),c.y()})));
        const int y1=std::min(ny-1,int(std::max({a.y(),b.y(),c.y()})));
        const int z0=std::max(0,int(std::min({a.z(),b.z(),c.z()})));
        const int z1=std::min(nz-1,int(std::max({a.z(),b.z(),c.z()})));
        for (int z=z0;z<=z1;++z) for (int y=y0;y<=y1;++y) {
            const double wa=edge(b,c,y+0.5,z+0.5);
            const double wb=edge(c,a,y+0.5,z+0.5);
            const double wc=edge(a,b,y+0.5,z+0.5);
            if (wa<0 || wb<0 || wc<0 || wa+wb+wc==0) continue;
            const double x=(wa*a.x()+wb*b.x()+wc*c.x())/(wa+wb+wc);
            // A center on the surface uses the positive-X side of the crossing.
            const int k=std::clamp(int(std::ceil(x-0.5-1e-10)),0,nx);
            rows[z*ny+y]^=(1u<<(k+1))-1u;
        }
    }

    TetMesh build() const {
        const int sy=nx+1, sz=sy*(ny+1);
        std::vector<int> map(sz*(nz+1),-1);
        std::vector<V3> points;
        std::vector<Tet> tets;
        // Reuse the project's conforming six-tet split for each occupied cell.
        const auto cell=TetMesh::box({1,1,1},{1,1,1});
        for (int z=0;z<nz;++z) for (int y=0;y<ny;++y) {
            const unsigned row=rows[z*ny+y];
            if (row&1u) fail("unpaired surface crossing");
            for (int x=0;x<nx;++x) {
                if (!(row&(2u<<x))) continue;
                std::array<int,8> ids;
                for (int i=0;i<8;++i) {
                    const int u=x+(i&1), v=y+((i>>1)&1), w=z+(i>>2);
                    int& id=map[u+sy*v+sz*w];
                    if (id<0) {
                        id=int(points.size());
                        points.push_back(V3(u,v,w).cwiseProduct(spacing));
                    }
                    ids[i]=id;
                }
                for (const auto& e:cell.elements()) {
                    auto tet=e.vertices;
                    for (int& id:tet) id=ids[id];
                    tets.push_back(tet);
                }
            }
        }
        if (tets.empty()) fail("no occupied cells at this resolution");
        Positions q(points.size(),3);
        for (int i=0;i<q.rows();++i) q.row(i)=points[i].transpose();
        const V3 lo=q.colwise().minCoeff(), hi=q.colwise().maxCoeff();
        const V3 origin((lo.x()+hi.x())/2,lo.y(),(lo.z()+hi.z())/2);
        q.rowwise()-=origin.transpose();
        q/=hi.y()-lo.y();
        TetMesh result(std::move(q),tets);
        std::vector<Face> surface;
        for (const auto& f:result.boundary()) surface.emplace_back(f.vertices.begin(),f.vertices.end());
        try {
            check_shell(surface,int(points.size()));
        } catch (const std::invalid_argument&) {
            fail("fragmented or pinched voxelization, try another resolution");
        }
        return result;
    }
};
}  // namespace

TetMesh voxelize_obj(const std::filesystem::path& path,int resolution) {
    if (resolution<2 || resolution>15) fail("resolution must be 2..15");
    auto s=parse(path);
    check_shell(s.faces,int(s.points.size()));
    V3 lo=s.points[s.faces.front().front()], hi=lo;
    for (const auto& f:s.faces) for (int v:f) {
        lo=lo.cwiseMin(s.points[v]);
        hi=hi.cwiseMax(s.points[v]);
    }
    V3 size=hi-lo;
    if (!size.allFinite() || size.minCoeff()<=0) fail("invalid surface bounds");
    size/=size.maxCoeff();
    if (size.minCoeff()<1e-6) fail("surface too thin");
    const auto count=[&](double d){ return std::max(1,int(std::lround(d*resolution))); };
    const int nx=count(size.x()), ny=count(size.y()), nz=count(size.z());
    const V3 dims(nx,ny,nz);
    Grid grid{nx,ny,nz,size.cwiseQuotient(dims),std::vector<unsigned>(ny*nz)};
    // Normalize first, keeping the ray predicates independent of input units.
    const auto point=[&](int i)->V3 {
        return (s.points[i]-lo).cwiseQuotient(hi-lo).cwiseProduct(dims);
    };
    for (const auto& f:s.faces) {
        const V3 a=point(f[0]);
        for (std::size_t j=2;j<f.size();++j) grid.rasterize(a,point(f[j-1]),point(f[j]));
    }
    return grid.build();
}

}  // namespace pd
